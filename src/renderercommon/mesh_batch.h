// Both MD3 and IQM feed the same tessellation buffers. The caller validates
// source indices and supplies one lookup entry per vertex, initialized to -1.
typedef struct {
	int vertices[SHADER_MAX_VERTEXES], indices[SHADER_MAX_INDEXES];
	int numVertices, numIndices;
} meshBatch_t;

static void R_NextMeshBatch( meshBatch_t *batch, int *lookup, int first,
                            const int *src, int remaining ) {
	int nv = 0, ni = 0, i;
	// Reserve a whole triangle and leave the sentinel slots untouched.
	while ( ni < remaining && nv + 3 < SHADER_MAX_VERTEXES && ni + 3 < SHADER_MAX_INDEXES ) {
		for ( i = 0; i < 3; i++ ) {
			int v = *src++;
			int *local = &lookup[v - first];
			if ( *local < 0 ) {
				*local = nv;
				batch->vertices[nv++] = v;
			}
			batch->indices[ni++] = *local;
		}
	}
	for ( i = 0; i < nv; i++ )
		lookup[batch->vertices[i] - first] = -1;
	batch->numVertices = nv;
	batch->numIndices = ni;
}
