// Feature detection as plugins do it: require throws when this script needs a part of the module
// that is not implemented, so the script's own fallback runs.
window.__needs = {};
try { require('crypto'); window.__needs.crypto = 'loaded'; } catch (e) { window.__needs.crypto = e.code; }
try { require('zlib'); window.__needs.zlib = 'loaded'; } catch (e) { window.__needs.zlib = e.code; }
function encrypt(key, iv) { return require('crypto').createCipheriv('aes-256-cbc', key, iv); }
function gunzipStream() { return require('zlib').createGunzip(); }
