// A CommonJS helper that wants a cipher: its own require('crypto') fails.
module.exports = function () {
  try { return typeof require('crypto').createCipheriv; } catch (e) { return e.code; }
};
