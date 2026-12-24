const messages = {
  filled: '已填入。',
  locked: 'GacPass 已锁定，请先解锁。',
  not_running: 'GacPass 没有运行，请先启动。',
  no_bridge: '无法启动桥接程序，请运行 GacPass 自带的 install-native-host.sh。',
  not_found: '页面已变化，请重新打开本窗口。',
  no_field: '当前页面没有可填写的密码框。',
  unsupported_page: '当前页面不支持填写。',
  error: '出错了，请重试。',
};

function show(text, entries = []) {
  document.getElementById('message').textContent = text;
  document.getElementById('entries').replaceChildren(...entries.map(entry => {
    const button = document.createElement('button');
    button.textContent = `${entry.title}（${entry.username}）`;
    button.addEventListener('click', () => fill(entry.id));
    return button;
  }));
}

async function fill(id) {
  show('正在填写…');
  const reply = await chrome.runtime.sendMessage({cmd: 'fill', id});
  show(messages[reply.status]);
}

async function start() {
  const reply = await chrome.runtime.sendMessage({cmd: 'list'});
  if (reply.status !== 'ok') return show(messages[reply.status]);
  if (reply.entries.length === 0) return show('没有匹配当前网站的条目。');
  if (reply.entries.length === 1) return fill(reply.entries[0].id);
  show('选择要填写的条目：', reply.entries);
}

start();
