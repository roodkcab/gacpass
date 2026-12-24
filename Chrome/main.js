const messages = {
  locked: ['GacPass 已锁定', '到 GacPass 里输入主密码，回来就能填。'],
  not_running: ['GacPass 没有运行', '请先启动 GacPass。'],
  no_bridge: ['无法启动桥接程序', '请运行 GacPass 自带的 install-native-host.sh。'],
  not_found: ['页面已变化', '请重新打开本窗口。'],
  no_field: ['没有可填写的密码框', '当前页面没有显示密码框。'],
  unsupported_page: ['当前页面不支持填写', '请在网站的登录页使用。'],
  no_match: ['没有匹配的条目', '没有匹配当前网站的条目。'],
  error: ['出错了', '请重试。'],
};
const $ = id => document.getElementById(id);

function showState(status) {
  $('list').hidden = true;
  $('state').hidden = false;
  [$('state-title').textContent, $('state-text').textContent] = messages[status];
}

// 和主程序用同样的算法选色，同一个条目颜色一致
function getTile(id) {
  let hash = 2166136261;
  for (const byte of new TextEncoder().encode(id)) hash = Math.imul(hash ^ byte, 16777619) >>> 0;
  return hash % 8;
}

function createRow(entry) {
  const row = $('entry').content.firstElementChild.cloneNode(true);
  const tile = row.querySelector('.tile');
  tile.classList.add(`tile-${getTile(entry.id)}`);
  tile.textContent = [...entry.title.toUpperCase()][0] ?? '?';
  row.querySelector('.title').textContent = entry.title;
  row.querySelector('.username').textContent = entry.username;
  row.addEventListener('click', () => fill(entry.id, row));
  return row;
}

async function showCode(code) {
  let copied = true;
  try {
    await navigator.clipboard.writeText(code);
  } catch (error) {
    console.error(error);
    copied = false;
  }
  $('code-label').textContent = copied ? '验证码已复制' : '验证码';
  $('digits').textContent = `${code.slice(0, 3)} ${code.slice(3)}`;
  $('code').hidden = false;
}

async function fill(id, row) {
  const reply = await chrome.runtime.sendMessage({cmd: 'fill', id});
  if (reply.status !== 'filled') {
    $('note').textContent = messages[reply.status].join('，');
    $('note').classList.add('failed');
    return;
  }
  document.querySelector('.filled')?.classList.remove('filled');
  row.classList.add('filled');
  $('code').hidden = true;
  if (reply.code) await showCode(reply.code);
}

async function start() {
  const reply = await chrome.runtime.sendMessage({cmd: 'list'});
  if (reply.status !== 'ok') return showState(reply.status);
  if (reply.entries.length === 0) return showState('no_match');
  $('host').textContent = reply.host;
  const rows = reply.entries.map(createRow);
  $('entries').replaceChildren(...rows);
  $('list').hidden = false;
  if (rows.length === 1) await fill(reply.entries[0].id, rows[0]);
}

start();
