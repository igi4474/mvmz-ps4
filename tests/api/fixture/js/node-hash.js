// Uses only implemented parts: require works.
window.__hash = require('crypto').createHash('sha256').update('abc').digest('hex');
window.__inflated = require('zlib').inflateSync(require('zlib').deflateSync('abc')).toString();
window.__fromModule = require('./js/libs/cipher-mod')();
