// Who may control this module: keys, not accounts.
//
// Each phone holds a P-256 key (in its Secure Enclave). The module keeps a list of grants, one per key:
// a role, optionally a set of zones, optionally an expiry. Requests are signed:
//   X-LB-Key:  the key's id (first 16 hex chars of its public key)
//   X-LB-Time: unix seconds (must be within 5 minutes of the module's clock)
//   X-LB-Sig:  hex r||s, ECDSA P-256 over SHA-256 of  METHOD "\n" PATH "\n" TIME "\n" hex(SHA-256(body))
// A module with no grants is "unclaimed" and stays open, as before. The first owner claims it on site by
// turning the controller's dial to OFF and back (the module sees the dial; a neighbour can't).
#pragma once
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace rb {

// SHA-256, used for request signatures and for storing invite secrets.
std::string sha256(const std::string& data);   // 32 raw bytes
void sha256_compress(uint32_t h[8], const unsigned char block[64]);   // one 64-byte block into the state h
std::string to_hex(const std::string& raw);
bool from_hex(const std::string& hex, std::string& raw);

// ECDSA P-256 check: pub = 64 bytes X||Y, sig = 64 bytes r||s, over SHA-256(message).
bool p256_verify(const std::string& pub, const std::string& message, const std::string& sig);

enum class Perm { View, Operate, Manage, Owner };

struct Grant {
  std::string key;          // 128 hex chars: X||Y
  std::string name;         // "Maria (gardener)"
  std::string role;         // owner | manager | operator | viewer
  std::vector<int> zones;   // empty = all zones
  int64_t expires = 0;      // unix seconds; 0 = never
  std::string by;           // id of the key that granted it ("" for the claiming owner)
  int64_t at = 0;
  std::string id() const { return key.substr(0, 16); }
  bool allows(Perm p) const;
  bool allows_zone(int z) const;
};

struct Invite {
  std::string id;           // first 8 hex of the secret's hash, for listing and cancelling
  std::string secret_hash;  // hex SHA-256 of the secret; the secret itself is never stored
  std::string role;
  std::vector<int> zones;
  int64_t access_expires = 0;   // expiry of the access it grants (0 = never)
  int64_t redeem_by = 0;        // the invite itself lapses after this
  std::string label;            // "Maria (gardener)"
  std::string by;
};

struct Activity {
  int64_t t = 0;
  std::string who;    // grant name, or "Unclaimed" / "On this network"
  std::string what;   // "Ran Zone 4 for 10 min"
};

class Auth {
 public:
  bool claimed() const { return !grants_.empty(); }

  // Persistence as lines in the module's state blob: "grant\t..." and "invite\t...".
  bool load_line(const std::string& line);
  std::string dump() const;

  struct Check {
    int status = 200;       // 200, 401 (who are you), 403 (not allowed)
    std::string error;
    const Grant* grant = nullptr;
  };
  // Verifies the signature headers (lowercase keys) and that the signer holds a live grant.
  Check verify(const std::string& method, const std::string& path, const std::string& body,
               const std::map<std::string, std::string>& headers, int64_t now);

  const std::vector<Grant>& grants() const { return grants_; }
  Grant* find(const std::string& id);
  void add(Grant g);   // replaces a grant for the same key
  bool remove(const std::string& id);
  int owners() const;

  std::vector<Invite>& invites() { return invites_; }
  void prune(int64_t now);   // drop lapsed invites and expired grants
  void reset() { grants_.clear(); invites_.clear(); seen_sigs_.clear(); }   // ownership reset at the dial

 private:
  std::vector<Grant> grants_;
  std::vector<Invite> invites_;
  std::map<std::string, int64_t> seen_sigs_;   // replay guard: signature -> time
};

std::string zones_csv(const std::vector<int>& z);
std::vector<int> parse_zones(const std::string& csv);
bool valid_role(const std::string& r);

}  // namespace rb
