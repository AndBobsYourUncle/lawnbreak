// Cross-check of the page's sealFor (web/seal.js) against core/seal.cpp:  make test-seal
//   seal_check keygen            -> prints a module key pair (priv hex, pub hex)
//   seal_check open PRIV PUB B64 -> prints the opened secret, or fails
#include <cstdio>
#include <cstring>
#include <string>

#include "../core/auth.hpp"
#include "../core/crypto.hpp"
#include "../core/seal.hpp"

int main(int argc, char** argv) {
  using namespace rb;
  if (argc == 2 && !strcmp(argv[1], "keygen")) {
    std::string priv, pub;
    p256_keypair(priv, pub);
    printf("%s %s\n", to_hex(priv).c_str(), to_hex(pub).c_str());
    return 0;
  }
  if (argc == 5 && !strcmp(argv[1], "open")) {
    std::string priv, pub, plain;
    from_hex(argv[2], priv);
    from_hex(argv[3], pub);
    if (!open_sealed(priv, pub, argv[4], plain)) { fprintf(stderr, "didn't open\n"); return 1; }
    printf("%s\n", plain.c_str());
    return 0;
  }
  return 2;
}
