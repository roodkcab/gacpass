const locales = ['zh_CN', 'en', 'ja', 'fr', 'de', 'es', 'ar'];
const localized = (...values) => values[locales.indexOf(i18n.getUILanguage())];
// Minimal WebExtension and DOM boundaries shared by the popup tests.
function browser(scenario) {
  const listeners = {};
  const on = name => ({addListener(fn) { listeners[name] = fn; }});
  const tab = {id: 7, windowId: 1, url: 'https://example.com/login'};
  const field = {type: 'password', checkVisibility: () => true, events: [],
    dispatchEvent(event) { this.events.push(event.type); }};
  const frame = {documentId: 'first', origin: 'https://example.com', location: {href: tab.url},
    addEventListener(name, fn) { listeners[name] = fn; }};
  const window = {addEventListener(name, fn) { listeners.popupHide = fn; }};
  const tabs = {query: async () => [tab], onActivated: on('activate'), onRemoved: on('remove')};
  if (scenario === 'loading') tabs.onUpdated = on('update');
  const scripting = {async executeScript({target, func, args = []}) {
    if (target.tabId !== tab.id || (target.documentIds && !target.documentIds.includes(frame.documentId))) return [];
    return [{frameId: 0, documentId: frame.documentId, result: func(...args)}];
  }};
  return {tabs, scripting, tab, frame, field, window, listeners};
}

// JavaScriptCore does not supply these Web APIs.
class URL {
  constructor(url) {
    const [, protocol, hostname] = /^([^:]+:)(?:[/][/]([^/]+))?/.exec(url);
    Object.assign(this, {protocol, hostname, origin: protocol + '//' + hostname});
  }
}
class Event { constructor(type) { this.type = type; } }
class TextEncoder { encode(text) { return [...text].map(c => c.charCodeAt(0)); } }

// JavaScriptCore supplies the packaged scripts. Only the browser APIs are simulated.
async function testPopup(adapter, platform, status) {
  const {tabs, scripting, window, frame: self} = browser();
  const top = self, location = self.location;
  const setTimeout = () => { check(platform === 'MacIntel' || platform === 'Win32'); };
  const clearTimeout = () => {};
  const calls = [];
  const elements = {entries: {replaceChildren() {}}};
  const document = {documentElement: {}, getElementById: id => elements[id] ||= {hidden: true}};
  const navigator = {platform};
  const localStorage = {profile: 'test'};
  const popup = {url: 'extension://own/main.html', id: 'own'};
  const check = condition => {
    if (!condition) throw Error([adapter, platform, status, JSON.stringify(calls)].join(' '));
  };
  let receive;
  const chrome = {i18n, tabs, scripting, runtime: {
    id: 'own',
    getURL: file => 'extension://own/' + file,
    onConnect: {addListener() {}},
    onMessage: {addListener(fn) { receive = fn; }},
    sendMessage(request) {
      if (request.cmd === 'list') return Promise.resolve({status, entries: []});
      check(JSON.stringify(request) === '{"cmd":"summon"}');
      return new Promise(resolve => receive(request, popup, resolve));
    },
    connectNative(host) {
      check(platform === 'Win32');
      let reply;
      return {
        postMessage(message) {
          calls.push([host, message]);
          Promise.resolve().then(() => reply({status: 'opened'}));
        },
        onMessage: {addListener(fn) { reply = fn; }},
        onDisconnect: {addListener() {}},
      };
    },
    async sendNativeMessage(host, message) {
      check(platform === 'MacIntel');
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
  check(document.documentElement.lang === i18n.getUILanguage());
  check(elements.confirm.textContent === localized('两边一致', 'Codes match', '一致する', 'Identiques', 'Identisch', 'Coinciden', 'متطابقان'));
  if (status === 'no_bridge' && platform === 'Win32') {
    check(elements['state-text'].textContent === localized('请在 GacPass 的“设备”页连接 Edge 和 Chrome。', 'Connect Edge and Chrome on the Devices page in GacPass.', 'GacPass の「端末」で Edge と Chrome に接続してください。', 'Connectez Edge et Chrome dans « Appareils » dans GacPass.', 'Verbinden Sie Edge und Chrome in GacPass unter „Geräte“.', 'Conecte Edge y Chrome en «Dispositivos» en GacPass.', 'اربط Edge وChrome من صفحة «الأجهزة» في GacPass.'));
  }
  if (status === 'compare') {
    check(elements['state-title'].textContent === localized('两个短码一样吗？', 'Do the codes match?', '短いコードは一致していますか？', 'Les deux codes sont-ils identiques ?', 'Stimmen die beiden Codes überein?', '¿Coinciden los dos códigos?', 'هل الرمزان القصيران متطابقان؟'));
    check(elements['state-text'].textContent === localized('请核对 GacPass“设备”页上的短码。', 'Compare this code with the one on the Devices page in GacPass.', 'GacPass の「端末」に表示された短いコードと照合してください。', 'Comparez ce code au code court affiché dans « Appareils » dans GacPass.', 'Vergleichen Sie den Code mit dem Kurzcode unter „Geräte“ in GacPass.', 'Compare este código con el código corto que aparece en «Dispositivos» en GacPass.', 'قارن هذا الرمز بالرمز القصير في صفحة «الأجهزة» في GacPass.'));
  }
  const expected = adapter === 'safari'
    ? ['com.github.roodkcab.gacpass', {cmd: 'summon'}] : ['com.unifs.gacpass', 'summon'];
  if (['MacIntel', 'Win32'].includes(platform) && ['not_running', 'locked'].includes(status)) {
    check(JSON.stringify(calls) === JSON.stringify([expected]));
    check(elements['state-title'].textContent === localized('请在 GacPass 里输入主密码', 'Enter your master password in GacPass', 'GacPass でマスターパスワードを入力してください', 'Saisissez votre mot de passe principal dans GacPass', 'Geben Sie Ihr Hauptpasswort in GacPass ein', 'Introduzca su contraseña principal en GacPass', 'أدخل كلمة المرور الرئيسية في GacPass'));
    check(!elements.summon.hidden && elements.pair.hidden);
    elements.continue.onclick();
    await Promise.resolve();
    check(calls.length === 1);
    await elements.summon.onclick();
    check(JSON.stringify(calls) === JSON.stringify([expected, expected]));
  } else {
    check(calls.length === 0 && elements.summon.hidden);
    if (status === 'locked') check(elements['state-title'].textContent === localized('GacPass 已锁定', 'GacPass is locked', 'GacPass はロック中です', 'GacPass est verrouillé', 'GacPass ist gesperrt', 'GacPass está bloqueado', 'تطبيق GacPass مقفل'));
    if (status === 'not_running') check(elements['state-title'].textContent === localized('请打开并解锁 GacPass', 'Open and unlock GacPass', 'GacPass を開いてロックを解除してください', 'Ouvrez et déverrouillez GacPass', 'Öffnen und entsperren Sie GacPass', 'Abra y desbloquee GacPass', 'افتح GacPass وألغِ القفل'));
  }
}
async function testResume(scenario, platform) {
  function check(ok, label) {
    if (!ok) throw Error(scenario + ': ' + label);
  }
  const {tabs, scripting, tab, frame: self, field, window, listeners} = browser(scenario);
  const top = self, location = self.location;
  const navigator = {platform};
  const localStorage = Object.freeze({profile: 'test'});
  const crypto = {randomUUID: () => 'popup-request'};
  const elements = {};
  const node = () => ({hidden: true, classList: {add() {}}, querySelector: node,
    addEventListener(name, fn) { this[name] = fn; }});
  let rows = [];
  const document = {documentElement: {}, getElementById: id => elements[id] ||= node(), querySelector: () => null,
    querySelectorAll: () => [field]};
  elements.entry = {content: {firstElementChild: {cloneNode: node}}};
  elements.entries = {replaceChildren(...items) { rows = items; }};

  let now = 0;
  const Date = {now: () => now};
  const timers = new Set();
  function setTimeout(fn, delay) {
    const timer = {fn, at: now + delay};
    timers.add(timer);
    return timer;
  }
  const clearTimeout = timer => timers.delete(timer);
  async function advance(ms) {
    now += ms;
    for (const timer of [...timers]) {
      if (timer.at <= now && timers.delete(timer)) await timer.fn();
    }
  }

  const entry = {id: 'one', title: 'One', username: 'test'};
  let lists = 0, gets = 0, opens = 0, release;
  const popup = {id: 'own', url: 'extension://own/main.html'};
  let receive, confirm;
  const runtime = {
    id: 'own', getURL: file => 'extension://own/' + file,
    onConnect: {addListener() {}},
    onMessage: {
      addListener(fn) { if (receive) confirm = fn; else receive = fn; },
      removeListener(fn) { check(confirm === fn, 'listener'); confirm = null; },
    },
    sendMessage(message) {
      return new Promise(resolve => {
        const send = message.check && !message.cmd ? confirm : receive;
        check(send(message, popup, resolve) === true, 'message not handled');
      });
    },
    async sendNativeMessage(host, request) {
      if (request.cmd === 'summon') {
        opens++;
        return {status: 'opened'};
      }
      check(request.host === 'example.com', 'host');
      if (request.cmd === 'get') {
        gets++;
        check(request.id === 'one', 'entry');
        if (scenario === 'during get') listeners.pagehide();
        if (scenario === 'closed during get') listeners.popupHide();
        if (scenario === 'relocked') return {status: 'locked'};
        return {status: 'ok', password: 'fixture'};
      }
      check(request.cmd === 'list', 'list');
      if (++lists === 1) return {status: 'not_running'};
      if (scenario === 'retry' || scenario === 'late') await new Promise(resolve => {
        check(!release, 'overlapping queries');
        release = resolve;
      });
      if (scenario === 'locked' && lists === 2) return {status: 'locked'};
      if (scenario === 'unpaired') return {status: 'unpaired'};
      if (scenario === 'during list') self.documentId = 'next';
      return {status: 'ok', entries: scenario === 'none' ? [] :
        scenario === 'many' ? [entry, {...entry, id: 'two'}] : [entry]};
    },
  };
  const chrome = {i18n, runtime, tabs, scripting};
  function loadBackground() { eval(scripts.safari + '\n' + scripts.background); }
  loadBackground();
  await eval(scripts.main);
  check(lists === 1 && opens === 1 && timers.size === 2, 'initial wait');
  check(elements['state-text'].textContent === localized('保持弹窗打开，解锁后会自动接着填写。', 'Keep this popup open. Filling will resume when you unlock GacPass.', 'この画面を開いたままにしてください。ロック解除後に入力を再開します。', 'Gardez cette fenêtre ouverte. Le remplissage reprendra après le déverrouillage.', 'Lassen Sie dieses Fenster geöffnet. Nach dem Entsperren geht das Ausfüllen weiter.', 'Mantenga abierta esta ventana. El formulario se seguirá rellenando tras el desbloqueo.', 'أبقِ النافذة المنبثقة مفتوحة. سيُستأنف الملء تلقائيًا بعد فتح القفل.'), 'wait text');
  const changes = {
    refresh() { self.documentId = 'next'; },
    navigate() { tab.url = 'https://example.com/next'; },
    switch() { tab.id = 9; },
    origin() { self.origin = 'null'; },
    back() { listeners.pagehide(); self.documentId = 'returned'; },
    restore() { listeners.pagehide(); },
    loading() {
      tab.status = 'loading';
      listeners.update?.(tab.id, {status: tab.status, url: tab.url}, tab);
    },
    reselect() { listeners.activate({windowId: 1, tabId: 9}); listeners.activate({windowId: 1, tabId: 7}); },
    remove() { listeners.remove(7); },
    close() { listeners.popupHide(); },
  };
  if (changes[scenario]) changes[scenario]();
  if (scenario === 'timeout') await advance(60000);
  if (scenario === 'retry' || scenario === 'late') {
    const pending = advance(1000);
    for (let i = 0; i < 50 && !release; i++) await Promise.resolve();
    check(!!release, 'pending list');
    await advance(58000);
    if (scenario === 'retry') {
      await elements.summon.onclick();
      check(opens === 2 && timers.size === 1, 'restart only deadline');
    }
    await advance(2000);
    check(lists === 2 && gets === 0, 'single outstanding list');
    release();
    await pending;
  } else {
    await advance(999);
    check(lists === 1, 'too early');
    await advance(1);
    if (scenario === 'locked') {
      check(lists === 2 && opens === 1 && gets === 0, 'still locked');
      await advance(1000);
    }
  }
  check(!timers.size && !confirm, 'finished');
  await advance(61000);
  const title = elements['state-title'].textContent;
  if (['one', 'locked', 'retry', 'loading'].includes(scenario)) {
    check(lists === (scenario === 'locked' ? 3 : 2), 'no extra list');
    check(gets === 1 && field.value === 'fixture' && field.events.join() === 'input,change', 'fill once');
    check(elements.state.hidden && !elements.list.hidden && rows.length === 1, 'show row');
  } else {
    check(!field.events.length && !field.value, 'unexpected fill');
    const got = ['during get', 'closed during get', 'relocked'].includes(scenario);
    check(gets === (got ? 1 : 0), 'get count');
    if (scenario === 'many') check(rows.length === 2 && !elements.list.hidden && elements.state.hidden, 'choices');
    else if (scenario === 'none') check(title === localized('没有匹配的条目', 'No matching entries', '一致する項目はありません', 'Aucune entrée trouvée', 'Keine passenden Einträge', 'No hay coincidencias', 'لا توجد عناصر مطابقة'), 'empty');
    else if (scenario === 'unpaired') check(title === localized('浏览器尚未配对', 'Browser not paired', 'ブラウザが未設定です', 'Navigateur non associé', 'Browser nicht gekoppelt', 'Navegador sin vincular', 'المتصفح غير مقترن') && !elements.pair.hidden, 'pair');
    else if (scenario === 'relocked') check(title === localized('GacPass 已锁定', 'GacPass is locked', 'GacPass はロック中です', 'GacPass est verrouillé', 'GacPass ist gesperrt', 'GacPass está bloqueado', 'تطبيق GacPass مقفل'), 'no second wait');
    else {
      const expired = ['timeout', 'late'].includes(scenario);
      check(title === (expired ? localized('等待解锁超时', 'Unlock timed out', 'ロック解除がタイムアウトしました', 'Délai de déverrouillage dépassé', 'Zeit zum Entsperren abgelaufen', 'Se agotó el tiempo de desbloqueo', 'انتهت مهلة فتح القفل') : localized('页面已变化', 'Page changed', 'ページが変わりました', 'Page modifiée', 'Seite geändert', 'La página ha cambiado', 'تغيّرت الصفحة')), 'stopped');
      check(elements['state-text'].textContent === localized('请重新打开插件。', 'Reopen the extension.', '拡張機能を開き直してください。', 'Rouvrez l’extension.', 'Öffnen Sie die Erweiterung erneut.', 'Vuelva a abrir la extensión.', 'أعد فتح الإضافة.'), 'reopen');
      if (changes[scenario] || scenario === 'timeout') check(lists === 1, 'no more lists');
    }
  }
}

async function testPairPage(adapter, url, hasField, hasMatch) {
  const {tabs, scripting, tab, frame: self, field, window} = browser();
  tab.url = self.location.href = url;
  const top = self, location = self.location;
  const edge = url?.startsWith('edge:');
  const navigator = {platform: adapter === 'safari' ? 'MacIntel' : 'Win32',
    userAgentData: {brands: [{brand: edge ? 'Microsoft Edge' : 'Google Chrome'}]}};
  const elements = {};
  const document = {documentElement: {}, getElementById: id => elements[id] ||= {hidden: true},
    querySelectorAll: () => hasField ? [field] : []};
  const localStorage = {profile: 'test'};
  const popup = {id: 'own', url: 'extension://own/main.html'};
  const calls = [];
  let receive, portReply, status = 'unpaired';
  function check(ok, label) {
    if (!ok) throw Error([adapter, url, status, label, calls].join(' '));
  }
  function native(request) {
    calls.push(request.cmd);
    if (request.cmd === 'result') return {status: 'paired'};
    check(request.browser === (adapter === 'safari' ? 'Safari' : edge ? 'Edge' : 'Chrome'), 'browser name');
    if (request.cmd === 'status') check(!('host' in request), 'internal page sent a host');
    return {status, entries: hasMatch ? [{id: 'one'}] : []};
  }
  const runtime = {
    id: 'own', getURL: file => 'extension://own/' + file,
    onConnect: {addListener() {}},
    onMessage: {addListener(fn) { receive = fn; }},
    sendMessage: request => new Promise(resolve => receive(request, popup, resolve)),
    connect() {
      calls.push('pair');
      return {onMessage: {addListener(fn) { portReply = fn; }}, onDisconnect: {addListener() {}}};
    },
    sendNativeMessage: async (_, request) => native(request),
    connectNative() {
      let reply;
      return {onMessage: {addListener(fn) { reply = fn; }}, onDisconnect: {addListener() {}},
        disconnect() {}, postMessage(request) { if (reply) reply(native(request)); }};
    },
  };
  const chrome = {i18n, runtime, tabs, scripting};
  eval(scripts[adapter] + '\n' + scripts.background);
  const open = () => eval(scripts.main);
  const title = () => elements['state-title'].textContent;
  const internal = !url?.startsWith('https:');
  const command = internal ? 'status' : 'list';
  for (const reason of ['new', 'removed']) {
    status = 'unpaired';
    calls.length = 0;
    await open();
    check(title() === i18n.getMessage('unpaired_title') && !elements.pair.hidden &&
      elements.list.hidden && elements.continue.hidden && elements.summon.hidden &&
      elements.compare.hidden && calls.join() === command, reason);
    elements.pair.onclick();
    check(calls.join() === command + ',pair', 'manual pair');
    // 2.0 understands list but returns error for status on an internal page.
    status = internal && reason === 'removed' ? 'error' : 'ok';
    await portReply({status: 'paired'});
    check(title() === i18n.getMessage('paired_title'), 'paired');
    check(elements.continue.hidden === !(hasField && hasMatch), 'continue');
    if (elements.continue.hidden) {
      const key = adapter === 'safari' ? '⌘Y' : 'Ctrl+Y';
      check(elements['state-text'].textContent.includes(key), 'login shortcut');
    }
    check(calls.join() === command + ',pair,' + command, 'no get or summon');
    if (internal) {
      for (status of ['ok', 'locked', 'not_running', 'error']) {
        calls.length = 0;
        await open();
        check(title() === i18n.getMessage('unsupported_page_title') &&
          elements.pair.hidden && elements.summon.hidden && calls.join() === 'status', 'unsupported');
      }
    }
  }
  if (adapter === 'safari') {
    localStorage.pendingPair = 'attempt';
    status = 'ok';
    await open();
    check(title() === i18n.getMessage('paired_title') &&
      elements.continue.hidden === !(hasField && hasMatch), 'reopened');
  }
}

let i18n;
async function test(locale) {
  const entries = JSON.parse(scripts[locale]);
  i18n = {
    getUILanguage: () => locale,
    getMessage(key, shortcut) {
      if (!entries[key]?.message) throw Error("Missing " + locale + "/" + key);
      return entries[key].message.replace('$1', shortcut);
    },
  };
  for (const scenario of ['one', 'many', 'none', 'unpaired', 'locked', 'refresh', 'navigate', 'switch',
    'origin', 'back', 'restore', 'loading', 'reselect', 'remove', 'close', 'during list', 'during get',
    'closed during get', 'relocked', 'timeout', 'late', 'retry']) {
    await testResume(scenario, 'MacIntel');
    await testResume(scenario, 'Win32');
  }
  for (const adapter of ['safari', 'chrome']) {
    for (const url of ['edge://extensions', 'chrome://newtab', 'about:blank', undefined, 'https://example.com/']) {
      await testPairPage(adapter, url, false, true);
    }
    await testPairPage(adapter, 'https://example.com/login', true, false);
    await testPairPage(adapter, 'https://example.com/login', true, true);
    for (const status of ['locked', 'not_running', 'unpaired', 'ok', 'no_match', 'unsupported_page',
      'no_bridge', 'error', 'paired', 'waiting', 'pair_failed', 'connecting', 'compare', 'no_field', 'not_found']) {
      await testPopup(adapter, 'MacIntel', status);
      if (adapter === 'chrome') await testPopup(adapter, 'Win32', status);
    }
  }
  await testPopup('chrome', 'Linux x86_64', 'locked');
  await testPopup('chrome', 'Linux x86_64', 'not_running');
}
async function allLanguages() {
  for (const locale of locales) await test(locale);
}
allLanguages().then(() => complete(''), error => complete(String(error)));
