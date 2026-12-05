// make test-seal: seal in JavaScript (web/index.html's LBSeal, as the page does), open in C++ (core/seal.cpp)
import { execFileSync } from "node:child_process";
import { readFileSync } from "node:fs";
// the page carries its own copy (one file to embed): take it from between the markers
const page = readFileSync(new URL("../web/index.html", import.meta.url), "utf8");
const src = page.slice(page.indexOf("// <seal>"), page.indexOf("// </seal>"));
const LBSeal = new Function(src + "\nreturn LBSeal;")();
const bin = new URL("../build/seal_check", import.meta.url).pathname;
// SHA-256 against a known answer first
const hex = (u8) => [...u8].map((x) => x.toString(16).padStart(2, "0")).join("");
if (hex(LBSeal.sha256(new TextEncoder().encode("abc"))) !== "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") throw new Error("sha256");
let ok = 0;
for (const secret of ["hunter2", "a Wi-Fi password with spaces & ünïcødé", "x".repeat(63), ""]) {
  const [priv, pub] = execFileSync(bin, ["keygen"]).toString().trim().split(" ");
  const sealed = LBSeal.sealFor(pub, secret);
  const out = execFileSync(bin, ["open", priv, pub, sealed]).toString().replace(/\n$/, "");
  if (out !== secret) throw new Error(`round trip: ${JSON.stringify(secret)} came back ${JSON.stringify(out)}`);
  // tampering is refused
  const raw = Buffer.from(sealed, "base64"); raw[raw.length - 40] ^= 1;
  let refused = false;
  try { execFileSync(bin, ["open", priv, pub, raw.toString("base64")], { stdio: "pipe" }); } catch { refused = true; }
  if (!refused) throw new Error("a changed byte was accepted");
  ok++;
}
console.log(`seal: ${ok}/4 sealed in JavaScript, opened in C++, tampering refused`);
