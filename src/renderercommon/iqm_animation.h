/*
===========================================================================
Copyright (C) 2011 Thilo Schulz <thilo@tjps.eu>
Copyright (C) 2011 Matthias Bentrup <matthias.bentrup@googlemail.com>
Copyright (C) 2000-2013 Darklegion Development

This file is part of Tremulous.

Quake III Arena source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation; either version 2 of the License,
or (at your option) any later version.

Quake III Arena source code is distributed in the hope that it will be
useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Quake III Arena source code; if not, write to the Free Software
Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
===========================================================================
*/

// Shared by the GL1 and GL2 IQM loaders and CPU skinning paths.
// 3x4 identity matrix
static float identityMatrix[12] = {
	1, 0, 0, 0,
	0, 1, 0, 0,
	0, 0, 1, 0
};

// "multiply" 3x4 matrices, these are assumed to be the top 3 rows
// of a 4x4 matrix with the last row = (0 0 0 1)
static void Matrix34Multiply( float *a, float *b, float *out ) {
	out[ 0] = a[0] * b[0] + a[1] * b[4] + a[ 2] * b[ 8];
	out[ 1] = a[0] * b[1] + a[1] * b[5] + a[ 2] * b[ 9];
	out[ 2] = a[0] * b[2] + a[1] * b[6] + a[ 2] * b[10];
	out[ 3] = a[0] * b[3] + a[1] * b[7] + a[ 2] * b[11] + a[ 3];
	out[ 4] = a[4] * b[0] + a[5] * b[4] + a[ 6] * b[ 8];
	out[ 5] = a[4] * b[1] + a[5] * b[5] + a[ 6] * b[ 9];
	out[ 6] = a[4] * b[2] + a[5] * b[6] + a[ 6] * b[10];
	out[ 7] = a[4] * b[3] + a[5] * b[7] + a[ 6] * b[11] + a[ 7];
	out[ 8] = a[8] * b[0] + a[9] * b[4] + a[10] * b[ 8];
	out[ 9] = a[8] * b[1] + a[9] * b[5] + a[10] * b[ 9];
	out[10] = a[8] * b[2] + a[9] * b[6] + a[10] * b[10];
	out[11] = a[8] * b[3] + a[9] * b[7] + a[10] * b[11] + a[11];
}

static void IQM_NormalizeRotation( vec4_t q ) {
	float len2 = DotProduct( q, q ) + q[3] * q[3];
	if ( len2 > 1e-12f ) {
		float scale = 1.0f / sqrtf( len2 );
		VectorScale( q, scale, q );
		q[3] *= scale;
	} else {
		VectorClear( q );
		q[3] = 1.0f;
	}
}

static void JointToMatrix( const vec4_t rot, const vec3_t scale, const vec3_t trans,
			   float *mat ) {
	float xx = 2.0f * rot[0] * rot[0];
	float yy = 2.0f * rot[1] * rot[1];
	float zz = 2.0f * rot[2] * rot[2];
	float xy = 2.0f * rot[0] * rot[1];
	float xz = 2.0f * rot[0] * rot[2];
	float yz = 2.0f * rot[1] * rot[2];
	float wx = 2.0f * rot[3] * rot[0];
	float wy = 2.0f * rot[3] * rot[1];
	float wz = 2.0f * rot[3] * rot[2];

	mat[ 0] = scale[0] * (1.0f - (yy + zz));
	mat[ 1] = scale[1] * (xy - wz);
	mat[ 2] = scale[2] * (xz + wy);
	mat[ 3] = trans[0];
	mat[ 4] = scale[0] * (xy + wz);
	mat[ 5] = scale[1] * (1.0f - (xx + zz));
	mat[ 6] = scale[2] * (yz - wx);
	mat[ 7] = trans[1];
	mat[ 8] = scale[0] * (xz - wy);
	mat[ 9] = scale[1] * (yz + wx);
	mat[10] = scale[2] * (1.0f - (xx + yy));
	mat[11] = trans[2];
}

// q and -q represent the same orientation. Select the shorter arc and use
// normalized linear interpolation near zero to avoid dividing by sin(0).
static void IQM_Blend( const iqmTransform_t *a, const iqmTransform_t *b,
                       float t, iqmTransform_t *out ) {
	float dot = DotProduct( a->rotate, b->rotate ) + a->rotate[3] * b->rotate[3];
	float wa = 1.0f - t, wb = t;
	int i;

	for ( i = 0; i < 3; i++ ) {
		out->translate[i] = wa * a->translate[i] + wb * b->translate[i];
		out->scale[i] = wa * a->scale[i] + wb * b->scale[i];
	}
	if ( fabsf( dot ) < 0.9995f ) {
		float angle = acosf( fabsf( dot ) );
		float invSin = 1.0f / sinf( angle );
		wa = sinf( wa * angle ) * invSin;
		wb = sinf( wb * angle ) * invSin;
	}
	if ( dot < 0.0f )
		wb = -wb;
	for ( i = 0; i < 4; i++ )
		out->rotate[i] = wa * a->rotate[i] + wb * b->rotate[i];
	IQM_NormalizeRotation( out->rotate );
}

static void ComputeJointMats( iqmData_t *data, int frame, int oldframe,
                              float backlerp, float *mat ) {
	int i;
	// Keep callers inside the interpolation interval checked at load time.
	if ( !(backlerp >= 0.0f) )
		backlerp = 0.0f;
	else if ( backlerp > 1.0f )
		backlerp = 1.0f;
	if ( !data->num_poses ) {
		Com_Memcpy( mat, data->jointMats, data->num_joints * 12 * sizeof(float) );
		return;
	}

	for ( i = 0; i < data->num_poses; i++ ) {
		int parent = data->jointParents[i];
		iqmTransform_t blended, *pose = data->poses + frame * data->num_poses + i;
		float local[12];

		if ( frame != oldframe && backlerp != 0.0f ) {
			IQM_Blend( pose, data->poses + oldframe * data->num_poses + i, backlerp, &blended );
			pose = &blended;
		}
		JointToMatrix( pose->rotate, pose->scale, pose->translate, local );
		if ( parent >= 0 )
			Matrix34Multiply( mat + 12 * parent, local, mat + 12 * i );
		else
			Com_Memcpy( mat + 12 * i, local, sizeof(local) );
	}
}

// Attachments use joint space directly. Vertices are stored in the bind pose.
static void ComputePoseMats( iqmData_t *data, int frame, int oldframe,
                             float backlerp, float *mat ) {
	int i;
	ComputeJointMats( data, frame, oldframe, backlerp, mat );
	for ( i = 0; i < data->num_joints; i++ ) {
		float skin[12];
		Matrix34Multiply( mat + 12 * i, data->inverseBind + 12 * i, skin );
		Com_Memcpy( mat + 12 * i, skin, sizeof(skin) );
	}
}
