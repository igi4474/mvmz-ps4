// Legacy RegExp statics (patches/quickjs/0002). Expected values checked against V8 (Node).
// Prints "RESULT: all N passed" on success.
const out = [];
const t = (name, got, want) => { if (got !== want) out.push(`FAIL ${name}: got ${JSON.stringify(got)} want ${JSON.stringify(want)}`); else out.push('ok ' + name); };
t('initial $1', RegExp.$1, '');
'<HP Cost: 25>'.match(/<HP COST:[ ](\d+)>/i); t('match $1', RegExp.$1, '25'); t('parseInt', parseInt(RegExp.$1), 25);
t('bracket $1', RegExp['$1'], '25');
'a-b c-d'.match(/(\w)-(\w)/g); t('global match last $1', RegExp.$1, 'c'); t('global $2', RegExp.$2, 'd');
/(x)?(y)/.exec('zy'); t('unmatched group', RegExp.$1, ''); t('$2', RegExp.$2, 'y');
t('lastMatch', RegExp.lastMatch, 'y'); t('$&', RegExp['$&'], 'y'); t('leftContext', RegExp.leftContext, 'z'); t('rightContext', RegExp.rightContext, '');
t('lastParen', RegExp.lastParen, 'y'); t('input', RegExp.input, 'zy');
'no'.match(/(q)/); t('failed match keeps $1', RegExp.$1, '');
/(a)(b)/.test('ab'); t('test sets $1', RegExp.$1, 'a');
'xay'.replace(/(a)/, '-'); t('replace sets $1', RegExp.$1, 'a');
'k1k2'.replace(/k(\d)/g, ''); t('delete fast path $1', RegExp.$1, '2');
'p:q'.split(/(:)/); t('split', RegExp.$1, ':');
'日本語テキスト'.match(/(本語)/); t('wide string', RegExp.$1, '本語'); t('wide left', RegExp.leftContext, '日');
t('not enumerable', Object.keys(RegExp).length, 0);
'abcdefghijkl'.match(/(a)(b)(c)(d)(e)(f)(g)(h)(i)(j)(k)/); t('$9', RegExp.$9, 'i'); t('lastParen >9', RegExp.lastParen, 'k');
console.log(out.join('\n'));
console.log(out.some(l => l.startsWith('FAIL')) ? 'RESULT: FAIL' : 'RESULT: all ' + out.length + ' passed');
