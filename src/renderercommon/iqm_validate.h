// Shared loader checks. Reject bad numeric data before allocating the model
// in the hunk. RE_ModelBounds also reads the first authored box directly.
#include <float.h>

static qboolean IQM_ValidWeight( float weight ) {
	return isfinite( weight ) && weight >= 0.0f && weight <= 1.0f;
}

static qboolean IQM_ValidPositions( const float *positions, int count ) {
	int i;
	// IQM_ValidAnimation limits each basis column to sqrt(FLT_MAX)/8
	// and translation to FLT_MAX/8. With up to four unit weights, the
	// three products and translation then fit in 7/8 of float range.
	const float limit = sqrtf( FLT_MAX ) / 4;
	for ( i = 0; i < count; i++ ) {
		if ( !isfinite( positions[i] ) || fabsf( positions[i] ) > limit )
			return qfalse;
	}
	return qtrue;
}

static qboolean IQM_ValidBounds( const iqmBounds_t *bounds ) {
	int i;
	for ( i = 0; i < 3; i++ ) {
		if ( !isfinite( bounds->bbmin[i] ) || !isfinite( bounds->bbmax[i] ) ||
		     bounds->bbmin[i] > bounds->bbmax[i] )
			return qfalse;
	}
	return isfinite( bounds->xyradius ) && bounds->xyradius >= 0.0f &&
	       isfinite( bounds->radius ) && bounds->radius >= 0.0f;
}

static qboolean IQM_ValidChannels( const iqmPose_t *pose ) {
	int i;
	for ( i = 0; i < 10; i++ ) {
		double maxValue = fabs( pose->channeloffset[i] );
		if ( !isfinite( pose->channeloffset[i] ) || !isfinite( pose->channelscale[i] ) )
			return qfalse;
		// Channels are unsigned shorts. Leave room to square all four
		// quaternion components when normalizing the decoded rotation.
		if ( pose->mask & (1u << i) )
			maxValue += 65535.0 * fabs( pose->channelscale[i] );
		if ( maxValue > FLT_MAX || ( i >= 3 && i < 7 && maxValue * maxValue >= FLT_MAX / 4 ) )
			return qfalse;
	}
	return qtrue;
}

static const unsigned short *IQM_DecodeChannels( const iqmPose_t *pose,
                                                const unsigned short *src, float values[10] ) {
	int k;
	for ( k = 0; k < 10; k++ ) {
		values[k] = pose->channeloffset[k];
		if ( pose->mask & (1u << k) )
			values[k] += *src++ * pose->channelscale[k];
	}
	return src;
}

// Local channels can be finite while their products overflow. Bound the
// actual frames before allocating permanent storage. Translation length
// and absolute scale stay below their endpoint maxima under interpolation.
// A normalized rotation preserves length, even between those endpoints.
static qboolean IQM_ValidAnimation( const iqmPose_t *poses, int joints, int frames,
                                    const unsigned short *src, const float *inverse ) {
	double scale[IQM_MAX_JOINTS] = {0}, offset[IQM_MAX_JOINTS] = {0};
	int f, i, k;
	for ( f = 0; f < frames; f++ ) {
		for ( i = 0; i < joints; i++ ) {
			float values[10];
			double distance2 = 0;
			src = IQM_DecodeChannels( &poses[i], src, values );
			for ( k = 0; k < 3; k++ ) {
				double t = values[k], s = fabs( values[7 + k] );
				distance2 += t * t;
				if ( s > scale[i] ) scale[i] = s;
			}
			if ( distance2 > offset[i] ) offset[i] = distance2;
		}
	}
	for ( i = 0; i < joints; i++ ) {
		int parent = poses[i].parent;
		double parentScale = parent < 0 ? 1 : scale[parent];
		double parentOffset = parent < 0 ? 0 : offset[parent];
		// Allow for single-precision roundoff along the joint chain.
		offset[i] = (parentOffset + parentScale * sqrt( offset[i] )) * 1.00001;
		scale[i] *= parentScale * 1.00001;
		if ( !(scale[i] <= FLT_MAX / 4 && offset[i] <= FLT_MAX / 4) )
			return qfalse;
	}
	for ( i = 0; i < joints; i++, inverse += 12 ) {
		// Bound each column after applying the inverse bind transform.
		// Skinning accumulates up to four unit weights and forms normal
		// matrix cofactors from two products of the resulting basis.
		for ( k = 0; k < 4; k++ ) {
			double column = fabs( inverse[k] ) + fabs( inverse[k + 4] ) + fabs( inverse[k + 8] );
			double value = scale[i] * column + (k == 3 ? offset[i] : 0);
			if ( value >= FLT_MAX / 8 || (k < 3 && value * value >= FLT_MAX / 64) )
				return qfalse;
		}
	}
	return qtrue;
}

// Parents precede children. Validate both the local transform and the
// composed matrices, so a hierarchy cannot silently overflow the inverse.
static qboolean IQM_BindJoint( const iqmJoint_t *joint, int index, float *bind, float *inverse ) {
	float base[12], inv[12], rotation[4], length2;
	float *out = bind + index * 12, *outInv = inverse + index * 12;
	int i;

	for ( i = 0; i < 3; i++ ) {
		if ( !isfinite( joint->translate[i] ) || !isfinite( joint->scale[i] ) ||
		     fabsf( joint->scale[i] ) <= 1e-8f )
			return qfalse;
	}
	Com_Memcpy( rotation, joint->rotate, sizeof(rotation) );
	length2 = DotProduct( rotation, rotation ) + rotation[3] * rotation[3];
	if ( !isfinite( length2 ) || length2 <= 1e-12f )
		return qfalse;
	IQM_NormalizeRotation( rotation );
	JointToMatrix( rotation, joint->scale, joint->translate, base );

	// Each row of the inverse is a column of the local basis divided
	// by its squared length, followed by the inverse translation.
	for ( i = 0; i < 3; i++ ) {
		float *row = inv + i * 4;
		VectorSet( row, base[i], base[i + 4], base[i + 8] );
		length2 = DotProduct( row, row );
		if ( !isfinite( length2 ) || length2 <= 0.0f )
			return qfalse;
		VectorScale( row, 1.0f / length2, row );
		row[3] = -DotProduct( row, joint->translate );
	}
	if ( joint->parent >= 0 ) {
		Matrix34Multiply( bind + 12 * joint->parent, base, out );
		Matrix34Multiply( inv, inverse + 12 * joint->parent, outInv );
	} else {
		Com_Memcpy( out, base, sizeof(base) );
		Com_Memcpy( outInv, inv, sizeof(inv) );
	}
	for ( i = 0; i < 12; i++ ) {
		if ( !isfinite( out[i] ) || !isfinite( outInv[i] ) )
			return qfalse;
	}
	return qtrue;
}
