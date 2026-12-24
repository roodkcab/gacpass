// 弹窗打开后才会工作：查询匹配的条目，把用户选中的那条填进当前标签页。
// 返回给弹窗的内容不含密码，验证码要显示和复制，会一起返回。

// 用户按快捷键或点按钮后，浏览器才临时给出当前标签页的网址和脚本权限（activeTab）
async function getActivePage() {
  const [tab] = await chrome.tabs.query({active: true, lastFocusedWindow: true});
  if (!tab?.url) return null;
  const url = new URL(tab.url);
  if (url.protocol !== 'http:' && url.protocol !== 'https:') return null;
  return {tabId: tab.id, origin: url.origin, host: url.hostname};
}

async function askGacPass(request) {
  try {
    return await chrome.runtime.sendNativeMessage('com.unifs.gacpass', request);
  } catch (error) {
    console.error(error);
    return {status: 'no_bridge'};
  }
}

// 在页面的各个框架里执行。credentials 为空时只检查有没有可填的密码框
function fillFrame(origin, credentials) {
  // 不能用 location.origin：沙箱框架的真实来源是 "null"，它却仍返回网址里的域名
  if (self.origin !== origin) return false;
  const inputs = [...document.querySelectorAll('input')]
    .filter(input => input.checkVisibility() && !input.disabled && !input.readOnly);
  const password = inputs.find(input => input.type === 'password');
  if (!password) return false;
  if (!credentials) return true;

  const fill = (input, value) => {
    if (!input || !value) return;
    input.value = value;
    input.dispatchEvent(new Event('input', {bubbles: true}));
    input.dispatchEvent(new Event('change', {bubbles: true}));
  };
  // 用户名是同一表单里密码框之前最近的文本框，验证码是紧跟其后的文本框
  const isText = input => ['text', 'email', 'tel', 'number'].includes(input?.type);
  const fields = inputs.filter(input => input.form === password.form);
  const index = fields.indexOf(password);
  fill(fields.slice(0, index).reverse().find(isText), credentials.username);
  fill(password, credentials.password);
  if (isText(fields[index + 1])) fill(fields[index + 1], credentials.code);
  return true;
}

function runInPage(target, origin, credentials) {
  return chrome.scripting.executeScript({target, func: fillFrame, args: [origin, credentials]});
}

async function list() {
  const page = await getActivePage();
  if (!page) return {status: 'unsupported_page'};
  return {...await askGacPass({cmd: 'list', host: page.host}), host: page.host};
}

// 重新读取标签页的网址，由主程序再次核对条目与它是否匹配，弹窗打开后页面跳转也不会填错
async function fill(id) {
  const page = await getActivePage();
  if (!page) return {status: 'unsupported_page'};
  const frames = await runInPage({tabId: page.tabId, allFrames: true}, page.origin, null);
  const documentIds = frames.filter(frame => frame.result).map(frame => frame.documentId);
  if (documentIds.length === 0) return {status: 'no_field'};

  const reply = await askGacPass({cmd: 'get', host: page.host, id});
  if (reply.status !== 'ok') return {status: reply.status};
  // 只发给刚才检查过的同源文档，跨源框架收不到密码
  const {username, password, code} = reply;
  await runInPage({tabId: page.tabId, documentIds}, page.origin, {username, password, code});
  return {status: 'filled', code};
}

chrome.runtime.onMessage.addListener((message, sender, sendResponse) => {
  // 页面进程也能以插件的名义发消息，只接受弹窗发来的
  if (sender.url !== chrome.runtime.getURL('main.html')) return;
  const task = message.cmd === 'list' ? list() : fill(message.id);
  task.catch(error => {
    console.error(error);
    return {status: 'error'};
  }).then(sendResponse);
  return true;
});
