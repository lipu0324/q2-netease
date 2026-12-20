// Hand credentials to the official CLI's config command in process. They are
// neither shell arguments nor part of the ZIP. The CLI maintains its own store.
'use strict';
const fs = require("node:fs");
const path = require("node:path");
const home = process.env.HOME;
const opt = process.argv[2];
if (opt !== "appId" && opt !== "privateKey") process.exit(2);
process.stdout.write = process.stderr.write = () => true;
try {
  let value;
  if (opt === "appId") {
    value = JSON.parse(fs.readFileSync(path.join(home, "config.json"), "utf8")).appId;
  } else {
    const pem = fs.readFileSync(path.join(home, "private.pem"), "utf8").trim();
    const key = require("node:crypto").createPrivateKey(
      pem.startsWith("-----BEGIN") ? pem : {key: Buffer.from(pem,"base64"),format:"der",type:"pkcs8"}
    );
    if (key.asymmetricKeyType !== "rsa") process.exit(3);
    value = key.export({format:"der",type:"pkcs8"}).toString("base64");
  }
  if (!value) process.exit(3);
  const entry = require.resolve("@music163/ncm-cli");
  process.argv = [process.execPath, entry, "config", "set", opt, String(value)];
  require(entry);
} catch { process.exit(4); }
