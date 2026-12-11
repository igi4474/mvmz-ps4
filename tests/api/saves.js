// Saves land inside the app's data folder whatever path a game builds (review findings 3 and 4).
// Run by ctest in two PS4-like layouts under <case>/data/mvmz-ps4/ (see CMakeLists.txt):
//   ps4:    games/fixture + --user user/fixture
//   prefix: games/fixture + --user games/fixture-user (a user folder whose name starts with the game
//           folder's: it must still be reachable)
// fs.realpathSync gives the on-disk path, which is what is checked.
const path = require('path'), fs = require('fs'), os = require('os');
const GAME = path.dirname(process.mainModule.filename);        // .../data/mvmz-ps4/games/fixture
const DATA = path.resolve(GAME, '../..');                       // .../data/mvmz-ps4
const inData = (p) => fs.realpathSync(p).startsWith(DATA + '/');
const USERDIR = fs.realpathSync('C:\\');

test('layout', () => {
  eq(path.basename(DATA), 'mvmz-ps4');
  ok(USERDIR.startsWith(DATA + '/') && !USERDIR.startsWith(GAME + '/'), 'user folder ' + USERDIR + ' is in the data folder, outside the game');
});

test('Windows paths are absolute in path.*', () => {
  eq(path.resolve('C:\\Users\\player', 'save'), 'C:/Users/player/save');
  eq(path.resolve(os.homedir(), 'MyGame', '..', 'save.dat'), 'C:/Users/player/save.dat');
  eq(path.resolve('/a', 'C:\\x', 'y'), 'C:/x/y', 'a later drive path starts over');
  eq(path.resolve('C:\\x', '/abs'), '/abs');
  eq(path.normalize('C:\\a\\..\\..\\b'), 'C:/b', 'no climbing above the drive');
  eq(path.normalize('C:\\'), 'C:/');
  eq(path.dirname('C:\\Users'), 'C:/'); eq(path.dirname('C:\\'), 'C:/'); eq(path.dirname('C:\\a\\b'), 'C:/a');
  eq(path.relative(os.homedir(), process.env.APPDATA), 'AppData/Roaming');
  eq(path.relative('C:\\a', 'D:\\b'), 'D:/b', 'another drive: the target itself');
  eq(path.parse('C:\\Users\\f.txt').root, 'C:/');
  eq(path.join(os.tmpdir(), 'x.tmp'), 'C:/Users/player/AppData/Local/Temp/x.tmp');
});

test('every way to build a save path lands in the data folder', () => {
  const env = process.env;
  const ways = {
    'resolve(homedir)': path.resolve(os.homedir(), 'MyGame', 'file1.sav'),
    'resolve(tmpdir)': path.resolve(os.tmpdir(), 'log.txt'),
    'join(APPDATA)': path.join(env.APPDATA, 'MyGame', 'file2.sav'),
    'concat LOCALAPPDATA': env.LOCALAPPDATA + '\\MyGame\\config.ini',
    'concat USERPROFILE Documents': env.USERPROFILE + '\\Documents\\My Games\\x\\save.dat',
    'resolve(TEMP)': path.resolve(env.TEMP, 'a.tmp'),
    'HOMEDRIVE+HOMEPATH': env.HOMEDRIVE + env.HOMEPATH + '\\h.sav',
    'PUBLIC': path.join(env.PUBLIC, 'p.sav'),
    'ProgramData': path.resolve(env.ProgramData, 'Pub', 'q.sav'),
    'userInfo().homedir': path.resolve(os.userInfo().homedir, 'u.sav'),
    'other drive': 'D:\\Saves\\d.sav',
    'drive root': 'C:\\root.sav',
    'MV save folder': GAME + '/save/file3.rpgsave',
    'relative to cwd': 'save/rel.rpgsave',
    'resolve(cwd)': path.resolve('save', 'res.rpgsave'),
    'climbs above C:': 'C:\\..\\..\\..\\..\\..\\..\\up.sav',
    'climbs out of homedir': path.resolve(os.homedir(), '..\\..\\..\\..\\..\\..\\..\\up2.sav'),
  };
  for (const [what, p] of Object.entries(ways)) {
    fs.mkdirSync(path.dirname(p), { recursive: true });
    fs.writeFileSync(p, what);
    eq(fs.readFileSync(p, 'utf8'), what, what + ' reads back');
    ok(inData(p), what + ': ' + p + ' -> ' + fs.realpathSync(p) + ' is outside ' + DATA);
    eq(fs.readFileSync(fs.realpathSync(p), 'utf8'), what, what + ' is where realpath says');
  }
  // the profile ones are in the user folder, not the game's
  for (const w of ['resolve(homedir)', 'resolve(tmpdir)', 'join(APPDATA)', 'concat LOCALAPPDATA', 'HOMEDRIVE+HOMEPATH', 'climbs out of homedir'])
    ok(fs.realpathSync(ways[w]).startsWith(USERDIR + '/'), w + ' in the user folder');
  ok(!fs.existsSync(GAME + '/C:') && !fs.existsSync(GAME + '/c:'), 'no literal C: folder in the game');
});

test('chdir to a drive path keeps relative paths there', () => {
  const before = process.cwd();
  process.chdir(process.env.APPDATA);
  eq(process.cwd(), 'C:/Users/player/AppData/Roaming');
  fs.writeFileSync('cwd.sav', 'x');
  ok(fs.realpathSync('cwd.sav').startsWith(USERDIR + '/'), 'relative write after chdir');
  process.chdir(before);
});

test('paths outside the data folder are refused', () => {
  for (const p of ['/tmp/mvmz-escape.sav', DATA + '/../escape.sav', GAME + '/../../../escape.sav']) {
    throws(() => fs.writeFileSync(p, 'x'), null, p);
  }
});
runAfterLoad();
