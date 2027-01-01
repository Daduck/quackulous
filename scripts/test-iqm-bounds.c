// Standalone CPU check. No renderer, graphics context or game data needed.
// From build/iqm-check, repeat with -DTEST_GL2 for the GL2 data layout:
// gcc -std=c11 -O2 -I ../windows-msvc/vcpkg_installed/x64-windows/include/SDL2 ../../scripts/test-iqm-bounds.c -o bounds.exe
#undef NDEBUG
#ifdef TEST_GL2
#include "../src/renderergl2/tr_local.h"
#else
#include "../src/renderergl1/tr_local.h"
#endif
#include "../src/renderercommon/iqm_animation.h"
#include "../src/renderercommon/iqm_bounds.h"
#include "../src/renderercommon/iqm_validate.h"

static int samples;

static void checkPoint( vec3_t box[2], float x, float y, float z ) {
	vec3_t point = {x, y, z};
	int k;
	for ( k = 0; k < 3; k++ ) {
		if ( !(box[0][k] <= point[k] && point[k] <= box[1][k]) ) {
			fprintf( stderr, "Sample %d, axis %d: %g outside [%g, %g]\n",
			         samples, k, point[k], box[0][k], box[1][k] );
			exit(1);
		}
	}
	samples++;
}

// Same root turn and child lift as write-iqm-fixture.ps1. The middle of
// the arc cannot be bounded by the union of the two authored frame boxes.
static void checkRotation( void ) {
	iqmData_t data = {0};
	iqmInfluenceBounds_t boxes[3];
	int parents[] = {-1, 0}, step;
	float inverse[24], xyz[] = {0,-49.5f,-39.5f, 0,49.5f,39.5f, 0,0,0};
	byte indices[] = {0,0,0,0, 1,0,0,0, 0,1,0,0};
	byte weights[] = {255,0,0,0, 255,0,0,0, 128,127,0,0};
	float authored[] = {0,-49.5f,-39.5f,0,49.5f,39.5f, -41,-25,-39.5f,45,25,47.5f};
	iqmTransform_t poses[] = {
		{{0,0,0}, {0,0,0,1}, {1,1,1}}, {{2,4,6}, {0,0,0,1}, {1,1,1}},
		{{2,0,0}, {0,0,0.8660254f,-0.5f}, {1,1,1}}, {{2,4,14}, {0,0,0,1}, {1,1,1}}
	};
	vec3_t box[2];

	memcpy( inverse, identityMatrix, sizeof(identityMatrix) );
	memcpy( inverse + 12, identityMatrix, sizeof(identityMatrix) );
	inverse[15] = -2; inverse[19] = -4; inverse[23] = -6;
	data.num_frames = data.num_poses = data.num_joints = 2;
	data.num_vertexes = 3;
	data.jointParents = parents;
	data.inverseBind = inverse;
	data.poses = poses;
	data.bounds = authored;
	data.influenceBounds = boxes;
	data.positions = xyz;
	data.blendIndexes = indices;
	data.blendWeightsType = IQM_UBYTE;
	data.blendWeights.b = weights;
	IQM_BuildInfluenceBounds( &data );
	for ( step = 0; step <= 256; step++ ) {
		float t = step / 256.0f;
		float angle = t * 2.0943951f;
		assert( IQM_ModelBounds( &data, 1, 0, 1 - t, box ) );
		checkPoint( box, 2*t - 49.5f*sinf(angle), -49.5f*cosf(angle), -39.5f );
		checkPoint( box, 2*t + 49.5f*sinf(angle), 49.5f*cosf(angle), 39.5f + 8*t );
		checkPoint( box, 2*t, 0, 8*t*127/255 );
		if ( step == 192 ) {
			assert( fabsf( box[0][0] + 48 ) < 0.001f && fabsf( box[1][0] - 51 ) < 0.001f );
			assert( box[1][1] - box[0][1] < 0.001f );
			printf("90 degree turn: x=[%.4f, %.4f], authored union=[-41, 45]\n", box[0][0], box[1][0]);
		}
	}
	assert( IQM_ModelBounds( &data, 1, 1, 0.75f, box ) && box[1][0] == 45 );
	assert( !IQM_ModelBounds( &data, -1, 0, 0.5f, box ) );
	assert( !IQM_ModelBounds( &data, 0, 2, 0.5f, box ) );
	assert( !IQM_ModelBounds( &data, 0, 1, NAN, box ) );
	assert( !IQM_ModelBounds( &data, 0, 1, INFINITY, box ) );
	{
		float skin[24];
		ComputePoseMats( &data, 0, 1, NAN, skin );
		assert( skin[3] == 0 );
		ComputePoseMats( &data, 0, 1, -FLT_MAX, skin );
		assert( skin[3] == 0 );
		ComputePoseMats( &data, 0, 1, FLT_MAX, skin );
		assert( skin[3] == 2 );
	}
	authored[0] = 1;
	assert( !IQM_ModelBounds( &data, 0, 1, 0, box ) );
	authored[0] = -INFINITY;
	assert( !IQM_ModelBounds( &data, 1, 0, 1, box ) );
	data.influenceBounds = NULL;
	assert( !IQM_ModelBounds( &data, 0, 1, 0.5f, box ) );
}

// Compare to RB_DrawIQMBatch's weighted matrix path. Include mirrored,
// collapsed and nonuniform scales, non-unit weight sums, a vertex without
// weights, a zero terminator, an unused joint and missing authored bounds.
static void checkScale( void ) {
	iqmData_t data = {0};
	iqmInfluenceBounds_t boxes[6];
	int parents[] = {-1,0,1,2,3}, step, i, j, k;
	float inverse[60], skin[60];
	float xyz[] = {17,2,5, -12,4,1, 0,7,30, -2,-5,9, -19,4,0};
	byte indices[] = {0,1,2,3, 1,3,0,0, 2,1,0,0, 3,0,1,0, 0,0,0,0};
	float weights[] = {.4f,.3f,.2f,.1f, 1,1,0,0, .3f,.4f,0,0, 1,0,1,0, 0,0,0,0};
	iqmTransform_t poses[10] = {0};
	vec3_t box[2];

	for ( i = 0; i < 5; i++ ) {
		memcpy( inverse + i * 12, identityMatrix, sizeof(identityMatrix) );
		poses[i].rotate[3] = 1;
		VectorSet( poses[i].scale, 1, 1, 1 );
		VectorSet( poses[i + 5].scale, -1, 2, 0.5f );
		VectorSet( poses[i + 5].translate, -7, 11, 40 );
		poses[i + 5].rotate[i % 3] = 1;
	}
	data.num_frames = 2;
	data.num_poses = data.num_joints = 5;
	data.num_vertexes = 5;
	data.jointParents = parents;
	data.inverseBind = inverse;
	data.poses = poses;
	data.influenceBounds = boxes;
	data.positions = xyz;
	data.blendIndexes = indices;
	data.blendWeightsType = IQM_FLOAT;
	data.blendWeights.f = weights;
	IQM_BuildInfluenceBounds( &data );
	for ( step = 0; step <= 256; step++ ) {
		float t = step / 256.0f;
		assert( IQM_ModelBounds( &data, 0, 1, t, box ) );
		ComputePoseMats( &data, 0, 1, t, skin );
		for ( i = 0; i < data.num_vertexes; i++ ) {
			float mat[12] = {0}, point[3];
			if ( weights[i*4] == 0 )
				memcpy( mat, identityMatrix, sizeof(mat) );
			for ( j = i*4; j < i*4 + 4 && weights[j] > 0; j++ )
				for ( k = 0; k < 12; k++ )
					mat[k] += weights[j] * skin[12 * indices[j] + k];
			for ( k = 0; k < 3; k++ )
				point[k] = DotProduct( mat + 4*k, xyz + 3*i ) + mat[4*k + 3];
			checkPoint( box, point[0], point[1], point[2] );
		}
	}
	poses[0].scale[0] = NAN;
	assert( !IQM_ModelBounds( &data, 0, 1, 0.5f, box ) );
}

static void checkLoaderInputs( void ) {
	iqmJoint_t joint = {0, -1, {12,-7,4}, {0,0,1,1}, {-2,3,4}};
	iqmBounds_t box = {{-8,-2,0}, {8,4,0}, 9, 9};
	iqmPose_t pose = {0};
	float bind[24], inverse[24], identity[12];
	float positions[] = {0, sqrtf( FLT_MAX ) / 4, -sqrtf( FLT_MAX ) / 4};
	int i;

	assert( IQM_ValidWeight( 0 ) && IQM_ValidWeight( 1 ) );
	assert( !IQM_ValidWeight( -0.01f ) && !IQM_ValidWeight( 1.01f ) );
	assert( !IQM_ValidWeight( INFINITY ) && !IQM_ValidWeight( NAN ) );
	assert( IQM_ValidPositions( positions, 3 ) );
	// A finite component can overflow after an ordinary 5x scale.
	positions[0] = FLT_MAX / 4;
	assert( !IQM_ValidPositions( positions, 3 ) );
	positions[0] = FLT_MAX;
	assert( !IQM_ValidPositions( positions, 3 ) );
	positions[0] = NAN;
	assert( !IQM_ValidPositions( positions, 3 ) );

	assert( IQM_ValidBounds( &box ) ); // A zero-thickness axis is legal.
	box.bbmax[2] = -1;
	assert( !IQM_ValidBounds( &box ) );
	box.bbmax[2] = INFINITY;
	assert( !IQM_ValidBounds( &box ) );
	box.bbmax[2] = NAN;
	assert( !IQM_ValidBounds( &box ) );
	box.bbmax[2] = 0;
	box.radius = -1;
	assert( !IQM_ValidBounds( &box ) );

	pose.mask = 1;
	pose.channelscale[0] = 2;
	assert( IQM_ValidChannels( &pose ) );
	pose.channelscale[0] = FLT_MAX;
	assert( !IQM_ValidChannels( &pose ) );
	pose.channelscale[0] = 0;
	pose.channeloffset[4] = NAN;
	assert( !IQM_ValidChannels( &pose ) );

	assert( IQM_BindJoint( &joint, 0, bind, inverse ) );
	joint.parent = 0;
	assert( IQM_BindJoint( &joint, 1, bind, inverse ) );
	Matrix34Multiply( bind + 12, inverse + 12, identity );
	for ( i = 0; i < 12; i++ )
		assert( fabsf( identity[i] - identityMatrix[i] ) < 0.0001f );
	joint.translate[0] = INFINITY;
	assert( !IQM_BindJoint( &joint, 1, bind, inverse ) );
	joint.translate[0] = FLT_MAX;
	assert( !IQM_BindJoint( &joint, 1, bind, inverse ) ); // overflow in parent product
	joint.translate[0] = 0;
	joint.scale[0] = INFINITY;
	assert( !IQM_BindJoint( &joint, 1, bind, inverse ) );
	joint.scale[0] = 0;
	assert( !IQM_BindJoint( &joint, 1, bind, inverse ) );
	joint.scale[0] = 1;
	joint.rotate[3] = NAN;
	assert( !IQM_BindJoint( &joint, 1, bind, inverse ) );
	joint.rotate[2] = joint.rotate[3] = 0;
	assert( !IQM_BindJoint( &joint, 1, bind, inverse ) );
}

static void checkAnimatedHierarchy( void ) {
	iqmPose_t poses[2] = {0};
	float inverse[24];
	unsigned short stream[] = {1,0, 0,1};
	int i;
	for ( i = 0; i < 2; i++ ) {
		memcpy( inverse + 12 * i, identityMatrix, sizeof(identityMatrix) );
		poses[i].parent = i - 1;
		poses[i].channeloffset[6] = 1;
		VectorSet( poses[i].channeloffset + 7, 1, 1, 1 );
	}
	assert( IQM_ValidAnimation( poses, 2, 1, NULL, inverse ) );
	// Each constant scale is finite. Their parent-child product is not.
	poses[0].channeloffset[7] = poses[1].channeloffset[7] = 1e20f;
	assert( IQM_ValidChannels( &poses[0] ) && IQM_ValidChannels( &poses[1] ) );
	assert( !IQM_ValidAnimation( poses, 2, 1, NULL, inverse ) );

	// Both endpoints pass independently, but the midpoint of the two
	// scale tracks would overflow the cofactor products for normals.
	for ( i = 0; i < 2; i++ ) {
		poses[i].mask = 1u << 7;
		poses[i].channeloffset[7] = 1;
		poses[i].channelscale[7] = 1e10f;
	}
	assert( IQM_ValidAnimation( poses, 2, 1, stream, inverse ) );
	assert( IQM_ValidAnimation( poses, 2, 1, stream + 2, inverse ) );
	assert( !IQM_ValidAnimation( poses, 2, 2, stream, inverse ) );
	poses[0].channelscale[7] = poses[1].channelscale[7] = -2.0f;
	assert( IQM_ValidAnimation( poses, 2, 2, stream, inverse ) );
	poses[0].channelscale[7] = 1e10f;
	poses[1].channeloffset[0] = 1e30f;
	assert( !IQM_ValidAnimation( poses, 2, 2, stream, inverse ) );
	poses[1].channeloffset[0] = 0;
	inverse[15] = 1e30f;
	assert( !IQM_ValidAnimation( poses, 2, 2, stream, inverse ) );
}

static void checkFogBounds( void ) {
	refEntity_t ent = {0};
	vec3_t local[2] = {{-1,2,-3}, {4,5,6}}, world[2];
	VectorSet( ent.origin, 10, 20, 30 );
	VectorSet( ent.axis[0], 0, 2, 0 );
	VectorSet( ent.axis[1], -3, 0, 0 );
	VectorSet( ent.axis[2], 0, 0, -1 );
	IQM_WorldBounds( &ent, local, world );
	assert( world[0][0] == -5 && world[1][0] == 4 );
	assert( world[0][1] == 18 && world[1][1] == 28 );
	assert( world[0][2] == 24 && world[1][2] == 33 );
}

int main( void ) {
	checkRotation();
	checkScale();
	checkLoaderInputs();
	checkAnimatedHierarchy();
	checkFogBounds();
	printf("IQM bounds: %d skinned positions inside the computed boxes\n", samples);
	return 0;
}
