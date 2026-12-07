/*
===========================================================================
OpenHazard2 — Native KTX1 Hardware-ASTC Texture Loader (Zero Dependencies)
Parses KTX1 containers holding ASTC 4x4 (0x93B0) or ASTC 6x6 (0x93B4)
mipmap chains into a tightly-packed block buffer for direct Vulkan upload
on ASTC-capable GPUs (Raspberry Pi 5 VideoCore VII, Apple Silicon, ARM).
===========================================================================
*/
// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef TR_KTX_ASTC_H
#define TR_KTX_ASTC_H

#ifndef VK_KTX_ASTC_4x4
#define VK_KTX_ASTC_4x4 0x93B0
#define VK_KTX_ASTC_6x6 0x93B4
#endif

static qboolean R_ASTCBlockDims( unsigned int fmt, int *bw, int *bh )
{
	switch ( fmt ) {
	case VK_KTX_ASTC_4x4:
		if ( bw ) *bw = 4;
		if ( bh ) *bh = 4;
		return qtrue;
	case VK_KTX_ASTC_6x6:
		if ( bw ) *bw = 6;
		if ( bh ) *bh = 6;
		return qtrue;
	default:
		return qfalse;
	}
}

static int R_ASTCMipSize( int width, int height, unsigned int fmt )
{
	int bw, bh;
	if ( !R_ASTCBlockDims( fmt, &bw, &bh ) ) {
		return 0;
	}
	if ( width < 1 ) width = 1;
	if ( height < 1 ) height = 1;
	return ( ( width + bw - 1 ) / bw ) * ( ( height + bh - 1 ) / bh ) * 16;
}

static unsigned int R_KtxReadU32LE( const byte *p )
{
	return (unsigned int)p[0]
		| ( (unsigned int)p[1] << 8 )
		| ( (unsigned int)p[2] << 16 )
		| ( (unsigned int)p[3] << 24 );
}

static qboolean R_LoadKTX1_ASTC(
	const char *baseName,
	byte **outPic,
	int *outWidth,
	int *outHeight,
	int *outVkFormat,
	int *outNumMips,
	qboolean *outHasAlpha,
	float outBloomRGB[3],
	qboolean *outHasBloom )
{
	static const byte ktxMagic[12] = {
		0xAB, 0x4B, 0x54, 0x58, 0x20, 0x31, 0x31, 0xBB, 0x0D, 0x0A, 0x1A, 0x0A
	};
	char ktxName[MAX_QPATH];
	union {
		byte *b;
		void *v;
	} buf;
	long len;
	unsigned int endianness, glType, glFormat, glInternalFormat;
	unsigned int pixelWidth, pixelHeight, pixelDepth;
	unsigned int numArrayElems, numFaces, numMips, bytesOfKV;
	unsigned int ofs, totalBytes, m;
	int mw, mh;
	qboolean hasAlpha = qtrue;
	qboolean hasBloom = qfalse;
	float bloomRGB[3] = { 0.0f, 0.0f, 0.0f };
	byte *dst, *writePtr;

	if ( outHasBloom ) {
		*outHasBloom = qfalse;
	}
	if ( !baseName || !baseName[0] || !outPic ) {
		return qfalse;
	}

	COM_StripExtension( baseName, ktxName, sizeof( ktxName ) );
	if ( !ktxName[0] ) {
		return qfalse;
	}
	Q_strcat( ktxName, sizeof( ktxName ), ".ktx" );

	buf.v = NULL;
	len = ri.FS_ReadFileEx( ktxName, &buf.v, qtrue );
	if ( len < 64 || !buf.b ) {
		if ( buf.v ) {
			ri.FS_FreeFile( buf.v );
		}
		return qfalse;
	}

	if ( memcmp( buf.b, ktxMagic, 12 ) != 0 ) {
		ri.FS_FreeFile( buf.v );
		return qfalse;
	}

	endianness       = R_KtxReadU32LE( buf.b + 12 );
	glType           = R_KtxReadU32LE( buf.b + 16 );
	glFormat         = R_KtxReadU32LE( buf.b + 24 );
	glInternalFormat = R_KtxReadU32LE( buf.b + 28 );
	pixelWidth       = R_KtxReadU32LE( buf.b + 36 );
	pixelHeight      = R_KtxReadU32LE( buf.b + 40 );
	pixelDepth       = R_KtxReadU32LE( buf.b + 44 );
	numArrayElems    = R_KtxReadU32LE( buf.b + 48 );
	numFaces         = R_KtxReadU32LE( buf.b + 52 );
	numMips          = R_KtxReadU32LE( buf.b + 56 );
	bytesOfKV        = R_KtxReadU32LE( buf.b + 60 );

	if ( endianness != 0x04030201u
		 || glType != 0 || glFormat != 0
		 || !R_ASTCBlockDims( glInternalFormat, NULL, NULL )
		 || pixelWidth < 1 || pixelWidth > 16384
		 || pixelHeight < 1 || pixelHeight > 16384
		 || pixelDepth != 0
		 || numArrayElems > 1
		 || numFaces != 1
		 || numMips < 1 || numMips > 16
		 || 64u + bytesOfKV > (unsigned int)len ) {
		ri.FS_FreeFile( buf.v );
		return qfalse;
	}

	/* Optional KTX1 key-value metadata: hasAlpha & bloomRGB */
	ofs = 64u;
	while ( ofs + 4u <= 64u + bytesOfKV ) {
		unsigned int kvSize = R_KtxReadU32LE( buf.b + ofs );
		unsigned int padded = ( kvSize + 3u ) & ~3u;
		ofs += 4u;
		if ( kvSize == 0 || ofs + kvSize > 64u + bytesOfKV ) {
			break;
		}
		if ( kvSize >= 10u && memcmp( buf.b + ofs, "hasAlpha\0", 9 ) == 0 ) {
			hasAlpha = ( buf.b[ofs + 9] != '0' ) ? qtrue : qfalse;
		} else if ( kvSize >= 14u && memcmp( buf.b + ofs, "bloomRGB\0", 9 ) == 0 ) {
			char tmp[32];
			unsigned int vlen = kvSize - 9u;
			int r = 0, g = 0, b = 0;
			if ( vlen >= sizeof( tmp ) ) {
				vlen = sizeof( tmp ) - 1;
			}
			memcpy( tmp, buf.b + ofs + 9, vlen );
			tmp[vlen] = '\0';
			if ( sscanf( tmp, "%d,%d,%d", &r, &g, &b ) == 3 ) {
				bloomRGB[0] = (float)r * ( 1.0f / 255.0f );
				bloomRGB[1] = (float)g * ( 1.0f / 255.0f );
				bloomRGB[2] = (float)b * ( 1.0f / 255.0f );
				hasBloom = qtrue;
			}
		}
		ofs += padded;
	}

	/* Pass 1: validate every mip level size and sum tightly-packed payload size */
	ofs = 64u + bytesOfKV;
	totalBytes = 0u;
	mw = (int)pixelWidth;
	mh = (int)pixelHeight;
	for ( m = 0; m < numMips; m++ ) {
		unsigned int imgSize, expected, pad;
		if ( ofs + 4u > (unsigned int)len ) {
			ri.FS_FreeFile( buf.v );
			return qfalse;
		}
		imgSize = R_KtxReadU32LE( buf.b + ofs );
		ofs += 4u;
		expected = (unsigned int)R_ASTCMipSize( mw, mh, glInternalFormat );
		pad = ( 3u - ( ( imgSize + 3u ) & 3u ) );
		if ( expected == 0 || imgSize != expected || ofs + imgSize > (unsigned int)len ) {
			ri.FS_FreeFile( buf.v );
			return qfalse;
		}
		totalBytes += imgSize;
		ofs += imgSize + pad;
		mw = ( mw > 1 ) ? ( mw >> 1 ) : 1;
		mh = ( mh > 1 ) ? ( mh >> 1 ) : 1;
	}

	dst = (byte *)ri.Malloc( (int)totalBytes );
	if ( !dst ) {
		ri.FS_FreeFile( buf.v );
		return qfalse;
	}

	/* Pass 2: copy tightly-packed mip chain without KTX1 length prefixes */
	ofs = 64u + bytesOfKV;
	writePtr = dst;
	for ( m = 0; m < numMips; m++ ) {
		unsigned int imgSize = R_KtxReadU32LE( buf.b + ofs );
		unsigned int pad = ( 3u - ( ( imgSize + 3u ) & 3u ) );
		ofs += 4u;
		memcpy( writePtr, buf.b + ofs, imgSize );
		writePtr += imgSize;
		ofs += imgSize + pad;
	}

	ri.FS_FreeFile( buf.v );

	*outPic = dst;
	if ( outWidth )    *outWidth = (int)pixelWidth;
	if ( outHeight )   *outHeight = (int)pixelHeight;
	if ( outVkFormat ) *outVkFormat = (int)glInternalFormat;
	if ( outNumMips )  *outNumMips = (int)numMips;
	if ( outHasAlpha ) *outHasAlpha = hasAlpha;
	if ( outBloomRGB && hasBloom ) {
		outBloomRGB[0] = bloomRGB[0];
		outBloomRGB[1] = bloomRGB[1];
		outBloomRGB[2] = bloomRGB[2];
	}
	if ( outHasBloom ) {
		*outHasBloom = hasBloom;
	}
	return qtrue;
}

#endif /* TR_KTX_ASTC_H */
