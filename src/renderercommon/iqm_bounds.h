// Shared by the GL1 and GL2 IQM loaders. One box per joint, plus a final
// identity box for vertices the renderer draws without any joint influence.
#include <float.h>

static void IQM_BuildInfluenceBounds( iqmData_t *data ) {
	int i, j, k;
	iqmInfluenceBounds_t *boxes = data->influenceBounds;

	for ( i = 0; i <= data->num_poses; i++ ) {
		for ( k = 0; k < 4; k++ ) {
			boxes[i].mins[k] = FLT_MAX;
			boxes[i].maxs[k] = -FLT_MAX;
		}
	}

	for ( i = 0; i < data->num_vertexes; i++ ) {
		int count = 0;
		float sum = 0.0f;
		vec4_t point;

		// Match RB_DrawIQMBatch, including its first zero weight terminator.
		while ( count < 4 ) {
			int index = 4 * i + count;
			float weight = data->blendWeightsType == IQM_FLOAT ?
				data->blendWeights.f[index] : data->blendWeights.b[index] / 255.0f;
			if ( weight <= 0.0f )
				break;
			sum += weight;
			count++;
		}

		// For S = sum(w), the skinned position is a convex combination
		// of M[j] * (S*x, S*y, S*z, S) with coefficients w[j]/S.
		// This also bounds exporters whose weights do not sum to one.
		point[3] = count ? sum : 1.0f;
		VectorScale( data->positions + 3 * i, point[3], point );
		for ( k = 0; k < 4; k++ ) {
			if ( !isfinite( point[k] ) ) {
				data->influenceBounds = NULL;
				return;
			}
		}
		for ( j = 0; j < ( count ? count : 1 ); j++ ) {
			int joint = count ? data->blendIndexes[4 * i + j] : data->num_poses;
			for ( k = 0; k < 4; k++ ) {
				if ( point[k] < boxes[joint].mins[k] ) boxes[joint].mins[k] = point[k];
				if ( point[k] > boxes[joint].maxs[k] ) boxes[joint].maxs[k] = point[k];
			}
		}
	}
}

static qboolean IQM_ModelBounds( iqmData_t *data, int frame, int oldframe,
                                 float backlerp, vec3_t bounds[2] ) {
	float skin[IQM_MAX_JOINTS * 12];
	int joint, axis, k;

	if ( frame < 0 || frame >= data->num_frames || oldframe < 0 ||
	     oldframe >= data->num_frames || !isfinite( backlerp ) )
		return qfalse;

	// Authored boxes describe individual frames. Their union need not
	// contain the arc of a rotating joint between those frames.
	if ( data->bounds && ( !data->num_poses || frame == oldframe ||
	     backlerp == 0.0f || backlerp == 1.0f ) ) {
		const float *box = data->bounds + 6 * ( backlerp == 1.0f ? oldframe : frame );
		VectorCopy( box, bounds[0] );
		VectorCopy( box + 3, bounds[1] );
		for ( axis = 0; axis < 3; axis++ ) {
			if ( !isfinite( bounds[0][axis] ) || !isfinite( bounds[1][axis] ) ||
			     bounds[0][axis] > bounds[1][axis] )
				return qfalse;
		}
		return qtrue;
	}

	if ( !data->influenceBounds )
		return qfalse;
	ComputePoseMats( data, frame, oldframe, backlerp, skin );
	VectorSet( bounds[0], FLT_MAX, FLT_MAX, FLT_MAX );
	VectorSet( bounds[1], -FLT_MAX, -FLT_MAX, -FLT_MAX );
	for ( joint = 0; joint <= data->num_poses; joint++ ) {
		const iqmInfluenceBounds_t *box = &data->influenceBounds[joint];
		const float *mat = joint == data->num_poses ? identityMatrix : skin + 12 * joint;
		if ( box->mins[3] > box->maxs[3] )
			continue;
		for ( axis = 0; axis < 3; axis++ ) {
			double lo = 0, hi = 0, magnitude = 0, pad;
			for ( k = 0; k < 4; k++ ) {
				double factor = mat[4 * axis + k];
				double a = factor * box->mins[k], b = factor * box->maxs[k];
				lo += factor < 0 ? b : a;
				hi += factor < 0 ? a : b;
				magnitude += fabs( a ) + fabs( b );
			}
			// Skinning accumulates the weighted matrices before applying
			// them. Include a small absolute margin for nearly edge-on
			// rotations and a relative margin for large translations.
			pad = 0.0001 + 16.0 * FLT_EPSILON * magnitude;
			lo -= pad;
			hi += pad;
			if ( !(lo >= -FLT_MAX && hi <= FLT_MAX) )
				return qfalse;
			if ( lo < bounds[0][axis] ) bounds[0][axis] = (float)lo;
			if ( hi > bounds[1][axis] ) bounds[1][axis] = (float)hi;
		}
	}
	return bounds[0][0] <= bounds[1][0];
}

// Fog volumes are world-aligned. Project the same pose box used for culling
// onto the world axes, including any scaling in the entity's basis.
static void IQM_WorldBounds( const refEntity_t *ent, vec3_t local[2], vec3_t world[2] ) {
	int axis, i;
	for ( axis = 0; axis < 3; axis++ ) {
		float lo = ent->origin[axis], hi = lo;
		for ( i = 0; i < 3; i++ ) {
			float scale = ent->axis[i][axis];
			lo += scale * local[scale < 0][i];
			hi += scale * local[scale >= 0][i];
		}
		world[0][axis] = lo;
		world[1][axis] = hi;
	}
}
