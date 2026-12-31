// JavaScriptCore supplies the packaged scripts. Only the browser APIs are simulated.
async function testPopup(adapter, platform, status) {
  const calls = [];
  const elements = {};
  const document = {getElementById: id => elements[id] ||= {hidden: true}};
  const navigator = {platform};
  const localStorage = {profile: 'test'};
  const popup = {url: 'extension://own/main.html', id: 'own'};
  const check = condition => {
    if (!condition) throw Error([adapter, platform, status, JSON.stringify(calls)].join(' '));
  };
  let receive;
  const chrome = {runtime: {
    id: 'own',
    getURL: file => 'extension://own/' + file,
    onConnect: {addListener() {}},
    onMessage: {addListener(fn) { receive = fn; }},
    sendMessage(request) {
      if (request.cmd === 'list') return Promise.resolve({status, entries: []});
      check(JSON.stringify(request) === '{"cmd":"summon"}');
      return new Promise(resolve => receive(request, popup, resolve));
    },
    async sendNativeMessage(host, message) {
      calls.push([host, message]);
      return {status: 'opened'};
    },
  }};
  eval(scripts[adapter] + '\n' + scripts.background);
  for (const sender of [{}, {id: 'own', url: 'https://example.com/'},
    {id: 'other', url: popup.url}, {id: 'own', url: 'extension://own/content.js'}]) {
    check(receive({cmd: 'summon'}, sender, () => {}) === undefined);
  }
  check(calls.length === 0);
  await eval(scripts.main);
  const expected = adapter === 'safari'
    ? ['com.github.roodkcab.gacpass', {cmd: 'summon'}] : ['com.unifs.gacpass', 'summon'];
  if (platform === 'MacIntel' && ['not_running', 'locked'].includes(status)) {
    check(JSON.stringify(calls) === JSON.stringify([expected]));
    check(elements['state-title'].textContent === '请在 GacPass 里输入主密码');
    check(!elements.summon.hidden && elements.pair.hidden);
    elements.continue.onclick();
    await Promise.resolve();
    check(calls.length === 1);
    await elements.summon.onclick();
    check(JSON.stringify(calls) === JSON.stringify([expected, expected]));
  } else {
    check(calls.length === 0 && elements.summon.hidden);
    if (status === 'locked') check(elements['state-title'].textContent === 'GacPass 已锁定');
    if (status === 'not_running') check(elements['state-title'].textContent === '请打开并解锁 GacPass');
  }
}
async function test() {
  for (const adapter of ['safari', 'chrome']) {
    for (const status of ['locked', 'not_running', 'unpaired', 'ok', 'no_match', 'unsupported_page',
      'no_bridge', 'error', 'paired', 'waiting', 'pair_failed']) {
      await testPopup(adapter, 'MacIntel', status);
    }
  }
  await testPopup('chrome', 'Linux x86_64', 'locked');
  await testPopup('chrome', 'Linux x86_64', 'not_running');
}
test().then(() => complete(''), error => complete(String(error)));
