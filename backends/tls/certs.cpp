// Certificates for the phone remote: the local authority, the server certificate it signs, and reading
// them back. Mbed TLS does the cryptography; random numbers come from its CTR-DRBG seeded by the system.
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <ctime>
#include <optional>

#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/oid.h>
#include <mbedtls/pk.h>
#include <mbedtls/x509_crt.h>
#include <psa/crypto.h>

#include "huysync/util/sha256.hpp"

#include "tls.hpp"

namespace huysync::backends::tls {
namespace {

constexpr std::int64_t kAuthorityDays = 3650;
constexpr std::int64_t kServerDays = 397;  // iPhones refuse a TLS server certificate valid for longer
constexpr std::size_t kPemMax = 8192;

// Mbed TLS objects freed on every path.
struct Rng {
  mbedtls_entropy_context entropy;
  mbedtls_ctr_drbg_context drbg;
  Rng() {
    mbedtls_entropy_init(&entropy);
    mbedtls_ctr_drbg_init(&drbg);
  }
  ~Rng() {
    mbedtls_ctr_drbg_free(&drbg);
    mbedtls_entropy_free(&entropy);
  }
  Rng(const Rng&) = delete;
  Rng& operator=(const Rng&) = delete;
  int seed() {
    static constexpr char kPersonal[] = "huysync-tls";
    return mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &entropy,
                                 reinterpret_cast<const unsigned char*>(kPersonal), sizeof(kPersonal) - 1);
  }
};
struct Pk {
  mbedtls_pk_context ctx;
  Pk() { mbedtls_pk_init(&ctx); }
  ~Pk() { mbedtls_pk_free(&ctx); }
  Pk(const Pk&) = delete;
  Pk& operator=(const Pk&) = delete;
};
struct Crt {
  mbedtls_x509_crt ctx;
  Crt() { mbedtls_x509_crt_init(&ctx); }
  ~Crt() { mbedtls_x509_crt_free(&ctx); }
  Crt(const Crt&) = delete;
  Crt& operator=(const Crt&) = delete;
};
struct Writer {
  mbedtls_x509write_cert ctx;
  Writer() { mbedtls_x509write_crt_init(&ctx); }
  ~Writer() { mbedtls_x509write_crt_free(&ctx); }
  Writer(const Writer&) = delete;
  Writer& operator=(const Writer&) = delete;
};

Error fail(const char* what, int code) {
  return Error{ErrorCode::kInternal, std::string(what) + " failed (Mbed TLS " + std::to_string(code) + ")"};
}

Status init_psa() {
  const psa_status_t s = psa_crypto_init();  // idempotent; TLS 1.3 and the key generation need it
  return s == PSA_SUCCESS ? ok_status() : Error{ErrorCode::kInternal, "PSA crypto could not start"};
}

// "YYYYMMDDhhmmss" in UTC, as X.509 validity takes it.
std::string x509_time(std::int64_t unix) {
  const auto t = static_cast<std::time_t>(unix);
  std::tm tm{};
  gmtime_r(&t, &tm);
  std::array<char, 64> buf{};  // room for any int the format could print, so no truncation
  std::snprintf(buf.data(), buf.size(), "%04d%02d%02d%02d%02d%02d", tm.tm_year + 1900, tm.tm_mon + 1,
                tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
  return buf.data();
}

std::int64_t to_unix(const mbedtls_x509_time& t) {
  std::tm tm{};
  tm.tm_year = t.year - 1900;
  tm.tm_mon = t.mon - 1;
  tm.tm_mday = t.day;
  tm.tm_hour = t.hour;
  tm.tm_min = t.min;
  tm.tm_sec = t.sec;
  return static_cast<std::int64_t>(timegm(&tm));
}

// Only letters, digits, spaces, '-', '.' and '_' go into a certificate's name: no escaping to get wrong.
std::string safe_name(std::string_view s) {
  std::string out;
  for (const char c : s) {
    if (std::isalnum(static_cast<unsigned char>(c)) != 0 || c == ' ' || c == '-' || c == '.' || c == '_')
      out += c;
    if (out.size() >= 48) break;
  }
  return out.empty() ? std::string("this computer") : out;
}

std::optional<std::array<unsigned char, 4>> ipv4(const std::string& s) {
  std::array<unsigned char, 4> out{};
  unsigned a = 0, b = 0, c = 0, d = 0;
  char tail = 0;
  if (std::sscanf(s.c_str(), "%u.%u.%u.%u%c", &a, &b, &c, &d, &tail) != 4 || a > 255 || b > 255 || c > 255 ||
      d > 255)
    return std::nullopt;
  out = {static_cast<unsigned char>(a), static_cast<unsigned char>(b), static_cast<unsigned char>(c),
         static_cast<unsigned char>(d)};
  return out;
}

Result<std::string> generate_key(Rng& rng, Pk& key) {
  int r = mbedtls_pk_setup(&key.ctx, mbedtls_pk_info_from_type(MBEDTLS_PK_ECKEY));
  if (r != 0) return fail("key setup", r);
  r = mbedtls_ecp_gen_key(MBEDTLS_ECP_DP_SECP256R1, mbedtls_pk_ec(key.ctx), mbedtls_ctr_drbg_random,
                          &rng.drbg);
  if (r != 0) return fail("key generation", r);
  std::array<unsigned char, kPemMax> pem{};
  r = mbedtls_pk_write_key_pem(&key.ctx, pem.data(), pem.size());
  if (r != 0) return fail("key export", r);
  return std::string(reinterpret_cast<const char*>(pem.data()));
}

Status serial(Rng& rng, Writer& w) {
  std::array<unsigned char, 16> s{};
  const int r = mbedtls_ctr_drbg_random(&rng.drbg, s.data(), s.size());
  if (r != 0) return fail("serial number", r);
  s[0] &= 0x7F;  // a positive integer
  s[0] |= 0x01;  // and never zero-led
  const int w2 = mbedtls_x509write_crt_set_serial_raw(&w.ctx, s.data(), s.size());
  return w2 == 0 ? ok_status() : Status(fail("serial number", w2));
}

Result<std::string> write_pem(Rng& rng, Writer& w) {
  std::array<unsigned char, kPemMax> pem{};
  const int r = mbedtls_x509write_crt_pem(&w.ctx, pem.data(), pem.size(), mbedtls_ctr_drbg_random, &rng.drbg);
  if (r != 0) return fail("certificate export", r);
  return std::string(reinterpret_cast<const char*>(pem.data()));
}

}  // namespace

Result<KeyPair> make_authority(std::string_view computer, std::int64_t now_unix) {
  if (auto s = init_psa(); !s) return s.error();
  Rng rng;
  if (const int r = rng.seed(); r != 0) return fail("random number seeding", r);
  Pk key;
  auto key_pem = generate_key(rng, key);
  if (!key_pem) return key_pem.error();
  Writer w;
  const std::string name = "CN=HuygenSync local authority (" + safe_name(computer) + "),O=HuygenSync";
  mbedtls_x509write_crt_set_version(&w.ctx, MBEDTLS_X509_CRT_VERSION_3);
  mbedtls_x509write_crt_set_md_alg(&w.ctx, MBEDTLS_MD_SHA256);
  mbedtls_x509write_crt_set_subject_key(&w.ctx, &key.ctx);
  mbedtls_x509write_crt_set_issuer_key(&w.ctx, &key.ctx);
  int r = mbedtls_x509write_crt_set_subject_name(&w.ctx, name.c_str());
  if (r == 0) r = mbedtls_x509write_crt_set_issuer_name(&w.ctx, name.c_str());
  if (r == 0)
    r = mbedtls_x509write_crt_set_validity(&w.ctx, x509_time(now_unix - 3600).c_str(),
                                           x509_time(now_unix + kAuthorityDays * 86400).c_str());
  if (r == 0) r = mbedtls_x509write_crt_set_basic_constraints(&w.ctx, 1, 0);
  if (r == 0)
    r = mbedtls_x509write_crt_set_key_usage(&w.ctx, MBEDTLS_X509_KU_KEY_CERT_SIGN | MBEDTLS_X509_KU_CRL_SIGN);
  if (r == 0) r = mbedtls_x509write_crt_set_subject_key_identifier(&w.ctx);
  if (r == 0) r = mbedtls_x509write_crt_set_authority_key_identifier(&w.ctx);
  if (r != 0) return fail("authority certificate", r);
  if (auto s = serial(rng, w); !s) return s.error();
  auto pem = write_pem(rng, w);
  if (!pem) return pem.error();
  return KeyPair{*pem, *key_pem};
}

Result<KeyPair> issue_server(const KeyPair& authority, std::span<const std::string> ips,
                             std::span<const std::string> names, std::int64_t now_unix) {
  if (ips.empty() && names.empty())
    return Error{ErrorCode::kInvalidArgument, "a certificate needs an address or a name"};
  if (auto s = init_psa(); !s) return s.error();
  Rng rng;
  if (const int r = rng.seed(); r != 0) return fail("random number seeding", r);
  Crt ca;
  int r = mbedtls_x509_crt_parse(&ca.ctx, reinterpret_cast<const unsigned char*>(authority.cert_pem.c_str()),
                                 authority.cert_pem.size() + 1);
  if (r != 0) return fail("reading the authority", r);
  Pk ca_key;
  r = mbedtls_pk_parse_key(&ca_key.ctx, reinterpret_cast<const unsigned char*>(authority.key_pem.c_str()),
                           authority.key_pem.size() + 1, nullptr, 0, mbedtls_ctr_drbg_random, &rng.drbg);
  if (r != 0) return fail("reading the authority's key", r);
  Pk key;
  auto key_pem = generate_key(rng, key);
  if (!key_pem) return key_pem.error();

  // Subject alternative names: what a phone's browser checks the address against.
  std::vector<std::array<unsigned char, 4>> ip_bytes;
  for (const auto& s : ips) {
    if (const auto b = ipv4(s)) ip_bytes.push_back(*b);
  }
  std::vector<mbedtls_x509_san_list> sans(ip_bytes.size() + names.size());
  std::size_t i = 0;
  for (auto& b : ip_bytes) {
    sans[i].node.type = MBEDTLS_X509_SAN_IP_ADDRESS;
    sans[i].node.san.unstructured_name.p = b.data();
    sans[i].node.san.unstructured_name.len = b.size();
    ++i;
  }
  for (const auto& n : names) {
    sans[i].node.type = MBEDTLS_X509_SAN_DNS_NAME;
    sans[i].node.san.unstructured_name.p = reinterpret_cast<unsigned char*>(const_cast<char*>(n.data()));
    sans[i].node.san.unstructured_name.len = n.size();
    ++i;
  }
  for (std::size_t k = 0; k + 1 < sans.size(); ++k) sans[k].next = &sans[k + 1];
  if (!sans.empty()) sans.back().next = nullptr;

  Writer w;
  const std::string subject = "CN=" + (names.empty() ? ips.front() : names.front()) + ",O=HuygenSync";
  char issuer[256];
  if (mbedtls_x509_dn_gets(issuer, sizeof(issuer), &ca.ctx.subject) < 0)
    return fail("reading the authority's name", -1);
  mbedtls_x509write_crt_set_version(&w.ctx, MBEDTLS_X509_CRT_VERSION_3);
  mbedtls_x509write_crt_set_md_alg(&w.ctx, MBEDTLS_MD_SHA256);
  mbedtls_x509write_crt_set_subject_key(&w.ctx, &key.ctx);
  mbedtls_x509write_crt_set_issuer_key(&w.ctx, &ca_key.ctx);
  r = mbedtls_x509write_crt_set_subject_name(&w.ctx, subject.c_str());
  if (r == 0) r = mbedtls_x509write_crt_set_issuer_name(&w.ctx, issuer);
  if (r == 0)
    r = mbedtls_x509write_crt_set_validity(&w.ctx, x509_time(now_unix - 3600).c_str(),
                                           x509_time(now_unix + kServerDays * 86400).c_str());
  if (r == 0) r = mbedtls_x509write_crt_set_basic_constraints(&w.ctx, 0, -1);
  if (r == 0) r = mbedtls_x509write_crt_set_key_usage(&w.ctx, MBEDTLS_X509_KU_DIGITAL_SIGNATURE);
  if (r == 0) {
    mbedtls_asn1_sequence eku{};
    eku.buf.tag = MBEDTLS_ASN1_OID;
    eku.buf.p = reinterpret_cast<unsigned char*>(const_cast<char*>(MBEDTLS_OID_SERVER_AUTH));
    eku.buf.len = MBEDTLS_OID_SIZE(MBEDTLS_OID_SERVER_AUTH);
    r = mbedtls_x509write_crt_set_ext_key_usage(&w.ctx, &eku);
  }
  if (r == 0)
    r = mbedtls_x509write_crt_set_subject_alternative_name(&w.ctx, sans.empty() ? nullptr : sans.data());
  if (r == 0) r = mbedtls_x509write_crt_set_subject_key_identifier(&w.ctx);
  if (r == 0) r = mbedtls_x509write_crt_set_authority_key_identifier(&w.ctx);
  if (r != 0) return fail("server certificate", r);
  if (auto s = serial(rng, w); !s) return s.error();
  auto pem = write_pem(rng, w);
  if (!pem) return pem.error();
  return KeyPair{*pem, *key_pem};
}

Result<CertInfo> inspect(std::string_view cert_pem) {
  const std::string pem(cert_pem);
  Crt crt;
  const int r =
      mbedtls_x509_crt_parse(&crt.ctx, reinterpret_cast<const unsigned char*>(pem.c_str()), pem.size() + 1);
  if (r != 0) return Error{ErrorCode::kCorrupt, "not a certificate"};
  CertInfo info;
  info.not_after = to_unix(crt.ctx.valid_to);
  info.ca = mbedtls_x509_crt_get_ca_istrue(&crt.ctx) == 1;
  for (const mbedtls_x509_sequence* s = &crt.ctx.subject_alt_names; s != nullptr && s->buf.p != nullptr;
       s = s->next) {
    mbedtls_x509_subject_alternative_name san{};
    if (mbedtls_x509_parse_subject_alt_name(&s->buf, &san) != 0) continue;
    const auto& u = san.san.unstructured_name;
    if (san.type == MBEDTLS_X509_SAN_DNS_NAME)
      info.names.emplace_back(reinterpret_cast<const char*>(u.p), u.len);
    if (san.type == MBEDTLS_X509_SAN_IP_ADDRESS && u.len == 4)
      info.ips.push_back(std::to_string(u.p[0]) + "." + std::to_string(u.p[1]) + "." +
                         std::to_string(u.p[2]) + "." + std::to_string(u.p[3]));
    mbedtls_x509_free_subject_alt_name(&san);
  }
  // Sorted: the order a certificate keeps them in is not one to depend on.
  std::sort(info.ips.begin(), info.ips.end());
  std::sort(info.names.begin(), info.names.end());
  const auto digest =
      util::sha256(std::string_view(reinterpret_cast<const char*>(crt.ctx.raw.p), crt.ctx.raw.len));
  static constexpr char kHex[] = "0123456789ABCDEF";
  for (std::size_t k = 0; k < digest.size(); ++k) {
    if (k) info.sha256 += ':';
    info.sha256 += kHex[digest[k] >> 4];
    info.sha256 += kHex[digest[k] & 15];
  }
  return info;
}

bool needs_reissue(const CertInfo& server, std::span<const std::string> ips,
                   std::span<const std::string> names, std::int64_t now_unix) {
  if (server.not_after - now_unix < kRenewBefore) return true;
  auto sorted = [](std::vector<std::string> v) {
    std::sort(v.begin(), v.end());
    return v;
  };
  return sorted(server.ips) != sorted({ips.begin(), ips.end()}) ||
         sorted(server.names) != sorted({names.begin(), names.end()});
}

}  // namespace huysync::backends::tls
