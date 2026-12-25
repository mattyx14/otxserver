/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: Paul E. Jones' SHA-1 implementation (1998)
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * SHA-1 implementation used for legacy hashing in the protocol.
 * Produces a 160-bit message digest from an input byte stream.
 */

#ifndef OTX_SHA1_H
#define OTX_SHA1_H

#include <cstdint>
#include <cstddef>

class SHA1
{
	public:
		SHA1();
		virtual ~SHA1() = default;

		// non-copyable
		SHA1(const SHA1&) = delete;
		SHA1& operator=(const SHA1&) = delete;

		void Reset();

		bool Result(uint32_t* message_digest_array);

		void Input(const uint8_t* message_array, std::size_t length);
		void Input(const char* message_array, std::size_t length);
		void Input(uint8_t message_element);
		void Input(char message_element);

		SHA1& operator<<(const char* message_array);
		SHA1& operator<<(const uint8_t* message_array);
		SHA1& operator<<(char message_element);
		SHA1& operator<<(uint8_t message_element);

	private:
		void ProcessMessageBlock();
		void PadMessage();

		inline uint32_t CircularShift(int bits, uint32_t word);

		uint32_t H[5]; // Message digest buffers

		uint32_t Length_Low;  // Message length in bits (low 32 bits)
		uint32_t Length_High; // Message length in bits (high 32 bits)

		uint8_t Message_Block[64]; // 512-bit message blocks
		int Message_Block_Index;   // Index into message block array

		bool Computed;  // Is the digest computed?
		bool Corrupted; // Is the message digest corrupted?
};

#endif // OTX_SHA1_H
