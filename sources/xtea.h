/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Reason184
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * XTEA system: Handles outgoing packet encryption with plain, SSE2, and AVX2
 * implementations selected at runtime.
 */

#ifndef OTX_XTEA_H
#define OTX_XTEA_H

#include <cstdint>
#include <cstddef>

// The length must be a multiple of 8. A zero length is supported.
void xteaEncryptPlain(uint8_t* buffer, size_t length, const uint32_t key[4]);
void xteaEncryptSSE2(uint8_t* buffer, size_t length, const uint32_t key[4]);
void xteaEncryptAVX2(uint8_t* buffer, size_t length, const uint32_t key[4]);

enum XteaImplementation
{
	XTEA_PLAIN,
	XTEA_SSE2,
	XTEA_AVX2
};

XteaImplementation getXteaImplementation(); // detected once
const char* getXteaImplementationName();
void xteaEncrypt(uint8_t* buffer, size_t length, const uint32_t key[4]);

#endif // OTX_XTEA_H
