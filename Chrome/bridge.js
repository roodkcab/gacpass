function openGacPass() {
  // Edge requires an object for sendNativeMessage. Keep the existing string on the wire.
  if (navigator.platform.startsWith('Win')) {
    return new Promise(resolve => {
      const bridge = openBridge('summon');
      bridge.onMessage.addListener(resolve);
      bridge.onDisconnect.addListener(() => {
        if (chrome.runtime.lastError) console.error(chrome.runtime.lastError.message);
        resolve({status: 'error'});
      });
    });
  }
  return chrome.runtime.sendNativeMessage('com.unifs.gacpass', 'summon');
}

function openBridge(id) {
  const bridge = chrome.runtime.connectNative('com.unifs.gacpass');
  bridge.postMessage(id);
  return bridge;
}

function browserName() {
  const brands = navigator.userAgentData?.brands?.map(item => item.brand) || [];
  if (brands.includes('Microsoft Edge') || /Edg\//.test(navigator.userAgent)) return 'Edge';
  if (brands.includes('Google Chrome')) return 'Chrome';
  if (brands.includes('Chromium')) return 'Chromium';
  return /Chrome\//.test(navigator.userAgent) ? 'Chrome' : '';
}

function askGacPass(profile, request) {
  if (request.cmd === 'list' || request.cmd === 'status') request.browser = browserName();
  return new Promise(resolve => {
    const bridge = openBridge(profile);
    bridge.onMessage.addListener(reply => {
      bridge.disconnect();
      resolve(reply);
    });
    bridge.onDisconnect.addListener(() => {
      if (chrome.runtime.lastError) console.error(chrome.runtime.lastError.message);
      resolve({status: 'no_bridge'});
    });
    bridge.postMessage(request);
  });
}

let pairResult = null;
function takePairResult() {
  const result = pairResult;
  pairResult = null;
  return result;
}

function startPair(profile, receive) {
  const bridge = openBridge(profile);
  pairResult = null;
  bridge.onMessage.addListener(receive);
  bridge.onDisconnect.addListener(() => {
    if (chrome.runtime.lastError) console.error(chrome.runtime.lastError.message);
    receive({status: 'pair_failed'});
  });
  bridge.postMessage('pair');
  return {
    confirm() { bridge.postMessage('confirm'); },
    close(result) {
      pairResult = result;
      bridge.disconnect();
    },
  };
}
