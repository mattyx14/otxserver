/**
 * OTX Server 2 - OpenTibia Engine
 * Author: Mattyx14
 * Based on: The Forgotten Server 0.3.7
 * License: GNU General Public License v3.0 - https://www.gnu.org/licenses/gpl-3.0.html
 *
 * RSA system: Handles server-side RSA key loading, decryption of
 * login packets, and public key export for the client.
 */

#include "otpch.h"
#include "rsa.h"

#include <fstream>
#include <cstring>

RSA::RSA()
{
	mpz_init2(m_p, 1024);
	mpz_init2(m_q, 1024);
	mpz_init2(m_d, 1024);
	mpz_init2(m_u, 1024);
	mpz_init2(m_dp, 1024);
	mpz_init2(m_dq, 1024);
	mpz_init2(m_mod, 1024);
	m_initialized = false;
}

RSA::~RSA()
{
	mpz_clear(m_p);
	mpz_clear(m_q);
	mpz_clear(m_d);
	mpz_clear(m_u);
	mpz_clear(m_dp);
	mpz_clear(m_dq);
	mpz_clear(m_mod);
}

bool RSA::initialize(const std::string& file)
{
	std::ifstream in(file);
	if (!in.is_open())
	{
		return false;
	}

	std::string pStr, qStr, dStr;

	if (!std::getline(in, pStr))
		return false;

	if (!std::getline(in, qStr))
		return false;

	if (!std::getline(in, dStr))
		return false;

	return initialize(pStr.c_str(), qStr.c_str(), dStr.c_str());
}

bool RSA::initialize(const char* p, const char* q, const char* d)
{
	std::lock_guard<std::recursive_mutex> lockClass(rsaLock);
	m_initialized = false;
	if (!p || !q || !d)
	{
		return false;
	}

	if (mpz_set_str(m_p, p, 10) != 0 || mpz_set_str(m_q, q, 10) != 0 || mpz_set_str(m_d, d, 10) != 0 || mpz_cmp_ui(m_p, 1) <= 0 ||
		mpz_cmp_ui(m_q, 1) <= 0 || mpz_cmp_ui(m_d, 0) <= 0 || mpz_cmp(m_p, m_q) == 0)
	{
		return false;
	}

	mpz_t pm1, qm1;
	mpz_init2(pm1, 520);
	mpz_init2(qm1, 520);

	mpz_sub_ui(pm1, m_p, 1);
	mpz_sub_ui(qm1, m_q, 1);

	if (mpz_invert(m_u, m_p, m_q) == 0)
	{
		mpz_clear(pm1);
		mpz_clear(qm1);
		return false;
	}

	mpz_mod(m_dp, m_d, pm1);
	mpz_mod(m_dq, m_d, qm1);
	mpz_mul(m_mod, m_p, m_q);
	if (mpz_sizeinbase(m_mod, 2) > 1024)
	{
		mpz_clear(pm1);
		mpz_clear(qm1);
		return false;
	}

	mpz_clear(pm1);
	mpz_clear(qm1);
	m_initialized = true;
	return true;
}

bool RSA::decrypt(char* msg, std::size_t length)
{
	std::lock_guard<std::recursive_mutex> lockClass(rsaLock);
	if (!m_initialized || !msg || length != 128)
	{
		return false;
	}

	mpz_t c, v1, v2, u2, tmp;
	mpz_init2(c, 1024);
	mpz_init2(v1, 1024);
	mpz_init2(v2, 1024);
	mpz_init2(u2, 1024);
	mpz_init2(tmp, 1024);

	mpz_import(c, 128, 1, 1, 0, 0, msg);

	mpz_mod(tmp, c, m_p);
	mpz_powm(v1, tmp, m_dp, m_p);

	mpz_mod(tmp, c, m_q);
	mpz_powm(v2, tmp, m_dq, m_q);

	mpz_sub(u2, v2, v1);
	mpz_mul(tmp, u2, m_u);

	mpz_mod(u2, tmp, m_q);
	if (mpz_cmp_si(u2, 0) < 0)
	{
		mpz_add(tmp, u2, m_q);
		mpz_set(u2, tmp);
	}

	mpz_mul(tmp, u2, m_p);
	mpz_set_ui(c, 0);
	mpz_add(c, v1, tmp);

	const std::size_t count = (mpz_sizeinbase(c, 2) + 7) / 8;
	if (count > length)
	{
		mpz_clear(c);
		mpz_clear(v1);
		mpz_clear(v2);
		mpz_clear(u2);
		mpz_clear(tmp);
		return false;
	}

	std::memset(msg, 0, length - count);
	if (count != 0)
	{
		mpz_export(&msg[length - count], nullptr, 1, 1, 0, 0, c);
	}

	mpz_clear(c);
	mpz_clear(v1);
	mpz_clear(v2);
	mpz_clear(u2);
	mpz_clear(tmp);
	return true;
}

bool RSA::getPublicKey(char* buffer, std::size_t length) const
{
	std::lock_guard<std::recursive_mutex> lockClass(rsaLock);
	if (!m_initialized || !buffer || length != 128)
	{
		return false;
	}

	const std::size_t count = (mpz_sizeinbase(m_mod, 2) + 7) / 8;
	if (count > length)
	{
		return false;
	}

	std::memset(buffer, 0, length - count);
	if (count != 0)
	{
		mpz_export(&buffer[length - count], nullptr, 1, 1, 0, 0, m_mod);
	}

	return true;
}
