/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: Paul E. Jones' SHA-1 implementation (1998)
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * SHA-1 implementation used for legacy hashing in the protocol.
 * Produces a 160-bit message digest from an input byte stream.
 */

#include "otpch.h"
#include "sha1.h"

SHA1::SHA1()
{
	Reset();
}

void SHA1::Reset()
{
	Length_Low = 0;
	Length_High = 0;
	Message_Block_Index = 0;

	H[0] = 0x67452301;
	H[1] = 0xEFCDAB89;
	H[2] = 0x98BADCFE;
	H[3] = 0x10325476;
	H[4] = 0xC3D2E1F0;

	Computed = false;
	Corrupted = false;
}

bool SHA1::Result(uint32_t* message_digest_array)
{
	if (!message_digest_array || Corrupted)
	{
		return false;
	}

	if (!Computed)
	{
		PadMessage();
		Computed = true;
	}

	for (int i = 0; i < 5; ++i)
	{
		message_digest_array[i] = H[i];
	}

	return true;
}

void SHA1::Input(const uint8_t* message_array, std::size_t length)
{
	if (length == 0)
	{
		return;
	}

	if (!message_array || Computed || Corrupted)
	{
		Corrupted = true;
		return;
	}

	while (length-- && !Corrupted)
	{
		Message_Block[Message_Block_Index++] = (*message_array & 0xFF);

		Length_Low += 8;
		Length_Low &= 0xFFFFFFFF;
		if (Length_Low == 0)
		{
			Length_High++;
			Length_High &= 0xFFFFFFFF;
			if (Length_High == 0)
			{
				Corrupted = true; // Message too long
			}
		}

		if (Message_Block_Index == 64)
		{
			ProcessMessageBlock();
		}

		++message_array;
	}
}

void SHA1::Input(const char* message_array, std::size_t length)
{
	Input(reinterpret_cast<const uint8_t*>(message_array), length);
}

void SHA1::Input(uint8_t message_element)
{
	Input(&message_element, 1);
}

void SHA1::Input(char message_element)
{
	Input(reinterpret_cast<const uint8_t*>(&message_element), 1);
}

SHA1& SHA1::operator<<(const char* message_array)
{
	if (!message_array)
	{
		Corrupted = true;
		return *this;
	}

	const char* p = message_array;
	while (*p)
	{
		Input(*p);
		++p;
	}

	return *this;
}

SHA1& SHA1::operator<<(const uint8_t* message_array)
{
	if (!message_array)
	{
		Corrupted = true;
		return *this;
	}

	const uint8_t* p = message_array;
	while (*p)
	{
		Input(*p);
		++p;
	}

	return *this;
}

SHA1& SHA1::operator<<(char message_element)
{
	Input(message_element);
	return *this;
}

SHA1& SHA1::operator<<(uint8_t message_element)
{
	Input(message_element);
	return *this;
}

void SHA1::ProcessMessageBlock()
{
	static constexpr uint32_t K[4] = {0x5A827999, 0x6ED9EBA1, 0x8F1BBCDC, 0xCA62C1D6};

	uint32_t W[80];
	for (int t = 0; t < 16; ++t)
	{
		W[t] = static_cast<uint32_t>(Message_Block[t * 4]) << 24;
		W[t] |= static_cast<uint32_t>(Message_Block[t * 4 + 1]) << 16;
		W[t] |= static_cast<uint32_t>(Message_Block[t * 4 + 2]) << 8;
		W[t] |= static_cast<uint32_t>(Message_Block[t * 4 + 3]);
	}

	for (int t = 16; t < 80; ++t)
	{
		W[t] = CircularShift(1, W[t - 3] ^ W[t - 8] ^ W[t - 14] ^ W[t - 16]);
	}

	uint32_t A = H[0];
	uint32_t B = H[1];
	uint32_t C = H[2];
	uint32_t D = H[3];
	uint32_t E = H[4];

	for (int t = 0; t < 20; ++t)
	{
		uint32_t temp = CircularShift(5, A) + ((B & C) | ((~B) & D)) + E + W[t] + K[0];
		temp &= 0xFFFFFFFF;
		E = D;
		D = C;
		C = CircularShift(30, B);
		B = A;
		A = temp;
	}

	for (int t = 20; t < 40; ++t)
	{
		uint32_t temp = CircularShift(5, A) + (B ^ C ^ D) + E + W[t] + K[1];
		temp &= 0xFFFFFFFF;
		E = D;
		D = C;
		C = CircularShift(30, B);
		B = A;
		A = temp;
	}

	for (int t = 40; t < 60; ++t)
	{
		uint32_t temp = CircularShift(5, A) + ((B & C) | (B & D) | (C & D)) + E + W[t] + K[2];
		temp &= 0xFFFFFFFF;
		E = D;
		D = C;
		C = CircularShift(30, B);
		B = A;
		A = temp;
	}

	for (int t = 60; t < 80; ++t)
	{
		uint32_t temp = CircularShift(5, A) + (B ^ C ^ D) + E + W[t] + K[3];
		temp &= 0xFFFFFFFF;
		E = D;
		D = C;
		C = CircularShift(30, B);
		B = A;
		A = temp;
	}

	H[0] = (H[0] + A) & 0xFFFFFFFF;
	H[1] = (H[1] + B) & 0xFFFFFFFF;
	H[2] = (H[2] + C) & 0xFFFFFFFF;
	H[3] = (H[3] + D) & 0xFFFFFFFF;
	H[4] = (H[4] + E) & 0xFFFFFFFF;

	Message_Block_Index = 0;
}

void SHA1::PadMessage()
{
	if (Message_Block_Index > 55)
	{
		Message_Block[Message_Block_Index++] = 0x80;
		while (Message_Block_Index < 64)
		{
			Message_Block[Message_Block_Index++] = 0;
		}

		ProcessMessageBlock();

		while (Message_Block_Index < 56)
		{
			Message_Block[Message_Block_Index++] = 0;
		}
	}
	else
	{
		Message_Block[Message_Block_Index++] = 0x80;
		while (Message_Block_Index < 56)
		{
			Message_Block[Message_Block_Index++] = 0;
		}
	}

	Message_Block[56] = static_cast<uint8_t>((Length_High >> 24) & 0xFF);
	Message_Block[57] = static_cast<uint8_t>((Length_High >> 16) & 0xFF);
	Message_Block[58] = static_cast<uint8_t>((Length_High >> 8) & 0xFF);
	Message_Block[59] = static_cast<uint8_t>(Length_High & 0xFF);
	Message_Block[60] = static_cast<uint8_t>((Length_Low >> 24) & 0xFF);
	Message_Block[61] = static_cast<uint8_t>((Length_Low >> 16) & 0xFF);
	Message_Block[62] = static_cast<uint8_t>((Length_Low >> 8) & 0xFF);
	Message_Block[63] = static_cast<uint8_t>(Length_Low & 0xFF);

	ProcessMessageBlock();
}

uint32_t SHA1::CircularShift(int bits, uint32_t word)
{
	return ((word << bits) & 0xFFFFFFFF) | ((word & 0xFFFFFFFF) >> (32 - bits));
}
