const {readFileSync} = require('node:fs');
const read = path => readFileSync(__dirname + '/../' + path, 'utf8');
const scripts = {
  chrome: read('Chrome/bridge.js'), safari: read('Safari/native.js'),
  background: read('Chrome/background.js'), main: read('Chrome/main.js'),
  ar: read('Chrome/_locales/ar/messages.json'),
  ja: read('Chrome/_locales/ja/messages.json'), fr: read('Chrome/_locales/fr/messages.json'),
  de: read('Chrome/_locales/de/messages.json'), es: read('Chrome/_locales/es/messages.json'),
  zh_CN: read('Chrome/_locales/zh_CN/messages.json'), en: read('Chrome/_locales/en/messages.json'),
};
process.exitCode = 1;
function complete(error) {
  if (error) throw Error(error);
  console.log('PASS Chrome and Safari popup: pairing, page eligibility, unlock and fill in seven languages');
  process.exitCode = 0;
}
eval(read('tests/Summon.js'));
