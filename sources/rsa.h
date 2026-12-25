/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * RSA system: Handles server-side RSA key loading, decryption of
 * login packets, and public key export for the client.
 */

#ifndef OTX_RSA_H
#define OTX_RSA_H

#include "otsystem.h"
#include <gmp.h>
#include <string>
#include <cstddef>
#include <mutex>

class RSA
{
	public:
		RSA();
		virtual ~RSA();

		RSA(const RSA&) = delete;
		RSA& operator=(const RSA&) = delete;

		bool initialize(const std::string& file);
		bool initialize(const char* p, const char* q, const char* d);

		bool decrypt(char* msg, std::size_t length);
		bool getPublicKey(char* buffer, std::size_t length) const;

	protected:
		mutable std::recursive_mutex rsaLock;

		mpz_t m_p;
		mpz_t m_q;
		mpz_t m_u;
		mpz_t m_d;
		mpz_t m_dp;
		mpz_t m_dq;
		mpz_t m_mod;
		bool m_initialized;
};

#endif // OTX_RSA_H
