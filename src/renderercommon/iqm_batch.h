// Shared by the GL1 and GL2 IQM loaders. All indices must stay inside the
// mesh, even when the file contains additional vertices in another mesh.
static qboolean IQM_ValidMesh( const iqmHeader_t *header, const iqmMesh_t *mesh ) {
	const iqmTriangle_t *triangles;
	unsigned int i, j;

	if ( mesh->first_vertex >= header->num_vertexes ||
	     mesh->num_vertexes > header->num_vertexes - mesh->first_vertex ||
	     mesh->first_triangle >= header->num_triangles ||
	     mesh->num_triangles > header->num_triangles - mesh->first_triangle ||
	     mesh->name >= header->num_text || mesh->material >= header->num_text )
		return qfalse;

	triangles = (const iqmTriangle_t *)((const byte *)header + header->ofs_triangles);
	for ( i = 0; i < mesh->num_triangles; i++ ) {
		for ( j = 0; j < 3; j++ ) {
			unsigned int vertex = triangles[mesh->first_triangle + i].vertex[j];
			if ( vertex - mesh->first_vertex >= mesh->num_vertexes )
				return qfalse;
		}
	}
	return qtrue;
}

// Keep the shared dynamic VAO and the GL1 scratch buffers small. Remap only
// oversized surfaces, once at registration, never during animation.
static void IQM_BuildBatches( srfIQModel_t *surf ) {
	iqmBatch_t *batch = &surf->batch;
	const int *src = surf->data->triangles + 3 * surf->first_triangle;
	int remaining = surf->num_triangles * 3;
	int vertices[SHADER_MAX_VERTEXES], indices[SHADER_MAX_INDEXES];
	int *lookup;
	int i;

	if ( surf->num_vertexes < SHADER_MAX_VERTEXES && remaining < SHADER_MAX_INDEXES ) {
		batch->firstVertex = surf->first_vertex;
		batch->numVertices = surf->num_vertexes;
		batch->indices = src;
		batch->numIndices = remaining;
		return;
	}

	lookup = ri.Malloc( surf->num_vertexes * (int)sizeof(int) );
	Com_Memset( lookup, -1, surf->num_vertexes * (int)sizeof(int) );
	while ( remaining ) {
		int nv = 0, ni = 0;
		int *remap;
		// Reserve a whole triangle and leave the sentinel slots untouched.
		while ( remaining && nv + 3 < SHADER_MAX_VERTEXES && ni + 3 < SHADER_MAX_INDEXES ) {
			for ( i = 0; i < 3; i++ ) {
				int v = *src++;
				int *local = &lookup[v - surf->first_vertex];
				if ( *local < 0 ) {
					*local = nv;
					vertices[nv++] = v;
				}
				indices[ni++] = *local;
			}
			remaining -= 3;
		}
		remap = ri.Hunk_Alloc( (nv + ni) * (int)sizeof(int), h_low );
		Com_Memcpy( remap, vertices, nv * sizeof(int) );
		Com_Memcpy( remap + nv, indices, ni * sizeof(int) );
		batch->vertices = remap;
		batch->numVertices = nv;
		batch->indices = remap + nv;
		batch->numIndices = ni;

		if ( remaining ) {
			for ( i = 0; i < nv; i++ )
				lookup[vertices[i] - surf->first_vertex] = -1;
			batch->next = ri.Hunk_Alloc( (int)sizeof(*batch), h_low );
			batch = batch->next;
		}
	}
	ri.Free( lookup );
}
