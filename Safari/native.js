// sendNativeMessage 每次只能回一条消息。pair 始终等到双方确认或取消，
// 用独立消息取短码、提交选择。事件页重启后用本次配对标识查询最终结果。
function openGacPass() {
  return chrome.runtime.sendNativeMessage('com.github.roodkcab.gacpass', {cmd: 'summon'});
}

function askGacPass(profile, request) {
  if (request.cmd === 'list' || request.cmd === 'status') request.browser = 'Safari';
  return chrome.runtime.sendNativeMessage('com.github.roodkcab.gacpass', {profile, ...request});
}

async function takePairResult(profile) {
  const attempt = localStorage.pendingPair;
  if (!attempt) return null;
  const reply = await askGacPass(profile, {cmd: 'result', attempt});
  if (reply.status !== 'waiting' && localStorage.pendingPair === attempt) {
    delete localStorage.pendingPair;
  }
  return reply;
}

function startPair(profile, receive) {
  const attempt = crypto.randomUUID();
  const send = cmd => askGacPass(profile, {cmd, attempt});
  let closed = false;
  let confirmed = false;
  let timer;
  const failed = () => receive({status: 'pair_failed'});
  async function compare() {
    const reply = await send('compare');
    if (closed) return;
    if (reply.status === 'connecting') timer = setTimeout(() => compare().catch(failed), 150);
    else receive(reply);
  }
  send('pair').then(receive, failed);
  compare().catch(failed);
  return {
    confirm() {
      localStorage.pendingPair = attempt;
      confirmed = true;
      send('confirm').then(reply => {
        if (reply.status !== 'waiting') failed();
      }, failed);
    },
    close(result) {
      closed = true;
      clearTimeout(timer);
      if (!confirmed) send('cancel').catch(() => console.error('配对取消消息发送失败'));
      if (!result && localStorage.pendingPair === attempt) delete localStorage.pendingPair;
    },
  };
}
