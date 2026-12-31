const messages = {
  locked: ['GacPass 已锁定', '到 GacPass 里输入主密码，回来就能填。'],
  not_running: ['请打开并解锁 GacPass', '解锁后请重新打开插件。'],
  unpaired: ['浏览器尚未配对', '请打开并解锁 GacPass，在“设备”页点“配对浏览器”，再回到这里。'],
  connecting: ['正在连接', '请保持弹窗打开。'],
  compare: ['两个短码一样吗？', '请核对 GacPass“设备”页上的短码。'],
  waiting: ['等待 GacPass 确认', '可以关闭弹窗。请在 GacPass 里核对短码并点“两边一致”。'],
  pair_failed: ['配对未完成', '请打开并解锁 GacPass，在“设备”页重新点“配对浏览器”。'],
  paired: ['配对完成', '现在可以填写登录信息。'],
  no_bridge: ['无法启动桥接程序', '请运行 GacPass 自带的 install-native-host.sh。'],
  not_found: ['页面已变化', '请重新打开本窗口。'],
  no_field: ['没有可填写的密码框', '当前页面没有显示密码框。'],
  unsupported_page: ['当前页面不支持填写', '请在网站的登录页使用。'],
  no_match: ['没有匹配的条目', '没有匹配当前网站的条目。'],
  error: ['出错了', '请重试。'],
};
const $ = id => document.getElementById(id);

// 配置文件只保存公开的随机标识，私钥和服务端指纹由桥接程序管理。
const profile = localStorage.profile ||= crypto.randomUUID().replaceAll('-', '');

let summoned = false;
async function summon() {
  try {
    const reply = await chrome.runtime.sendMessage({cmd: 'summon'});
    if (reply.status !== 'opened') console.error('未能打开 GacPass');
  } catch (error) {
    console.error(error);
  }
}
$('summon').onclick = summon;

function canSummon(status) {
  return (status === 'locked' || status === 'not_running') && navigator.platform.startsWith('Mac');
}

function showState(status) {
  const canOpen = canSummon(status);
  $('summon').hidden = !canOpen;
  $('pair').hidden = canOpen || !['unpaired', 'not_running', 'pair_failed', 'error'].includes(status);
  $('compare').hidden = status !== 'compare';
  $('continue').hidden = status !== 'paired';
  $('list').hidden = true;
  $('state').hidden = false;
  [$('state-title').textContent, $('state-text').textContent] = canOpen
    ? ['请在 GacPass 里输入主密码', '解锁后请重新打开插件。'] : messages[status];
  if (canOpen && !summoned) {
    summoned = true;
    summon();
  }
}

$('pair').onclick = () => {
  showState('connecting');
  const port = chrome.runtime.connect({name: profile});
  let finished = false;
  port.onMessage.addListener(reply => {
    if (reply.status === 'compare') $('short-code').textContent = reply.code;
    else finished = true;
    showState(reply.status);
  });
  port.onDisconnect.addListener(() => {
    if (!finished) showState('pair_failed');
  });
  $('confirm').onclick = () => {
    port.postMessage('confirm');
    showState('waiting');
  };
  $('cancel').onclick = () => {
    port.disconnect();
    showState('pair_failed');
  };
};
$('continue').onclick = () => {
  $('state').hidden = true;
  start();
};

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

let fillSequence = 0;
async function fill(id, row) {
  const sequence = ++fillSequence;
  const reply = await chrome.runtime.sendMessage({cmd: 'fill', profile, id});
  if (sequence !== fillSequence) return;
  if (reply.status !== 'filled') {
    if (canSummon(reply.status)) return showState(reply.status);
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
  const reply = await chrome.runtime.sendMessage({cmd: 'list', profile});
  if (reply.status !== 'ok') return showState(reply.status);
  if (reply.entries.length === 0) return showState('no_match');
  $('host').textContent = reply.host;
  const rows = reply.entries.map(createRow);
  $('entries').replaceChildren(...rows);
  $('list').hidden = false;
  if (rows.length === 1) await fill(reply.entries[0].id, rows[0]);
}

start();
