// Repack only oversized MD3 surfaces, once per LOD. Each resulting surface
// keeps its skin name, shaders, winding, texture coordinates and every frame.
// The regular mesh, projection shadow and VAO paths then use identical batches.
#ifdef Q3_LITTLE_ENDIAN
#include "mesh_batch.h"

static qboolean MD3_Range( int end, int offset, int count, int stride ) {
	return offset >= 0 && offset <= end && count >= 0 && count <= (end - offset) / stride;
}

static qboolean MD3_Validate( const md3Header_t *h, int size, qboolean *split ) {
	int i, j, pos;
	if ( size < (int)sizeof(*h) || h->version != MD3_VERSION ||
	     h->numFrames < 1 || h->numFrames > MD3_MAX_FRAMES ||
	     (unsigned)h->numTags > MD3_MAX_TAGS || (unsigned)h->numSurfaces > MD3_MAX_SURFACES ||
	     h->ofsEnd > size || h->ofsSurfaces < (int)sizeof(*h) || h->ofsSurfaces > h->ofsEnd ||
	     !MD3_Range( h->ofsSurfaces, h->ofsFrames, h->numFrames, sizeof(md3Frame_t) ) ||
	     !MD3_Range( h->ofsSurfaces, h->ofsTags, h->numTags * h->numFrames, sizeof(md3Tag_t) ) )
		return qfalse;

	for ( i = 0; i < h->numTags * h->numFrames; i++ ) {
		const md3Tag_t *tags = (const md3Tag_t *)((const byte *)h + h->ofsTags);
		if ( !memchr( tags[i].name, 0, sizeof(tags[i].name) ) )
			return qfalse;
	}
	pos = h->ofsSurfaces;
	for ( i = 0; i < h->numSurfaces; i++ ) {
		const md3Surface_t *s;
		const md3Triangle_t *tri;
		const md3Shader_t *shader;
		if ( !MD3_Range( h->ofsEnd, pos, 1, sizeof(*s) ) )
			return qfalse;
		s = (const md3Surface_t *)((const byte *)h + pos);
		if ( s->ofsEnd < (int)sizeof(*s) || s->ofsEnd > h->ofsEnd - pos ||
		     s->numFrames != h->numFrames || (unsigned)s->numVerts > MD3_MAX_VERTS ||
		     (unsigned)s->numTriangles > MD3_MAX_TRIANGLES || (unsigned)s->numShaders > MD3_MAX_SHADERS ||
		     !memchr( s->name, 0, sizeof(s->name) ) ||
		     !MD3_Range( s->ofsEnd, s->ofsTriangles, s->numTriangles, sizeof(*tri) ) ||
		     !MD3_Range( s->ofsEnd, s->ofsShaders, s->numShaders, sizeof(*shader) ) ||
		     !MD3_Range( s->ofsEnd, s->ofsSt, s->numVerts, sizeof(md3St_t) ) ||
		     !MD3_Range( s->ofsEnd, s->ofsXyzNormals, s->numVerts * s->numFrames, sizeof(md3XyzNormal_t) ) )
			return qfalse;
		shader = (const md3Shader_t *)((const byte *)s + s->ofsShaders);
		for ( j = 0; j < s->numShaders; j++ )
			if ( !memchr( shader[j].name, 0, sizeof(shader[j].name) ) )
				return qfalse;
		tri = (const md3Triangle_t *)((const byte *)s + s->ofsTriangles);
		for ( j = 0; j < s->numTriangles; j++ ) {
			int k;
			for ( k = 0; k < 3; k++ )
				if ( (unsigned)tri[j].indexes[k] >= (unsigned)s->numVerts )
					return qfalse;
		}
		if ( s->numVerts >= SHADER_MAX_VERTEXES || s->numTriangles * 3 >= SHADER_MAX_INDEXES )
			*split = qtrue;
		pos += s->ofsEnd;
	}
	return qtrue;
}

static void MD3_WriteBatch( md3Surface_t *dst, const md3Surface_t *s, const meshBatch_t *b, int bytes ) {
	const md3St_t *st = (const md3St_t *)((const byte *)s + s->ofsSt);
	const md3XyzNormal_t *xyz = (const md3XyzNormal_t *)((const byte *)s + s->ofsXyzNormals);
	md3St_t *outSt;
	md3XyzNormal_t *outXyz;
	int i, frame;
	*dst = *s;
	dst->numVerts = b->numVertices;
	dst->numTriangles = b->numIndices / 3;
	dst->ofsShaders = sizeof(*dst);
	dst->ofsTriangles = dst->ofsShaders + dst->numShaders * (int)sizeof(md3Shader_t);
	dst->ofsSt = dst->ofsTriangles + b->numIndices * (int)sizeof(int);
	dst->ofsXyzNormals = dst->ofsSt + b->numVertices * (int)sizeof(md3St_t);
	dst->ofsEnd = bytes;
	Com_Memcpy( (byte *)dst + dst->ofsShaders, (const byte *)s + s->ofsShaders, s->numShaders * sizeof(md3Shader_t) );
	Com_Memcpy( (byte *)dst + dst->ofsTriangles, b->indices, b->numIndices * sizeof(int) );
	outSt = (md3St_t *)((byte *)dst + dst->ofsSt);
	outXyz = (md3XyzNormal_t *)((byte *)dst + dst->ofsXyzNormals);
	for ( i = 0; i < b->numVertices; i++ )
		outSt[i] = st[b->vertices[i]];
	for ( frame = 0; frame < s->numFrames; frame++ )
		for ( i = 0; i < b->numVertices; i++ )
			*outXyz++ = xyz[frame * s->numVerts + b->vertices[i]];
}

// Size pass followed by an exact allocation. Bound duplication of animated
// vertices on poorly localized meshes before allocating temporary storage.
static int MD3_Repack( const md3Header_t *h, md3Header_t *out ) {
	const md3Surface_t *s = (const md3Surface_t *)((const byte *)h + h->ofsSurfaces);
	int lookup[MD3_MAX_VERTS], pos = h->ofsSurfaces, count = 0, i;
	meshBatch_t b;
	const int limit = 64 * 1024 * 1024;
	// Allow for GL2's expanded xyz, normal, tangent and bitangent arrays.
	// Keep the same acceptance threshold on GL1 and GL2.
	size_t expanded = pos;
	if ( out )
		Com_Memcpy( out, h, pos );
	for ( i = 0; i < h->numSurfaces; i++, s = (const md3Surface_t *)((const byte *)s + s->ofsEnd) ) {
		int left = s->numTriangles * 3;
		const int *src = (const int *)((const byte *)s + s->ofsTriangles);
		if ( s->numVerts < SHADER_MAX_VERTEXES && left < SHADER_MAX_INDEXES ) {
			expanded += s->ofsEnd + (size_t)s->numVerts * s->numFrames * (12 * sizeof(float) - sizeof(md3XyzNormal_t));
			if ( expanded > (size_t)limit )
				return 0;
			if ( out )
				Com_Memcpy( (byte *)out + pos, s, s->ofsEnd );
			pos += s->ofsEnd;
			count++;
			continue;
		}
		Com_Memset( lookup, -1, s->numVerts * sizeof(int) );
		while ( left ) {
			int bytes;
			R_NextMeshBatch( &b, lookup, 0, src, left );
			bytes = (int)sizeof(*s) + s->numShaders * (int)sizeof(md3Shader_t) +
			        b.numIndices * (int)sizeof(int) + b.numVertices *
			        ((int)sizeof(md3St_t) + s->numFrames * (int)sizeof(md3XyzNormal_t));
			expanded += bytes + (size_t)b.numVertices * s->numFrames * (12 * sizeof(float) - sizeof(md3XyzNormal_t));
			if ( expanded > (size_t)limit )
				return 0;
			if ( out )
				MD3_WriteBatch( (md3Surface_t *)((byte *)out + pos), s, &b, bytes );
			pos += bytes;
			count++;
			src += b.numIndices;
			left -= b.numIndices;
		}
	}
	if ( out ) {
		out->numSurfaces = count;
		out->ofsEnd = pos;
	}
	return pos;
}
#endif

static md3Header_t *MD3_Prepare( void *file, int size, const char *name ) {
#ifdef Q3_LITTLE_ENDIAN
	qboolean split = qfalse;
	md3Header_t *out;
	int bytes;
	if ( !MD3_Validate( file, size, &split ) )
		return NULL;
	bytes = MD3_Repack( file, NULL );
	if ( !bytes || ((md3Header_t *)file)->ofsEnd > (64 << 20) )
		return NULL;
	if ( !split )
		return file;
	out = ri.Hunk_AllocateTempMemory( bytes );
	MD3_Repack( file, out );
	ri.Printf( PRINT_ALL, "Batched MD3 %s into %d surfaces\n", name, out->numSurfaces );
	return out;
#else
	return size >= (int)sizeof(md3Header_t) ? file : NULL;
#endif
}
