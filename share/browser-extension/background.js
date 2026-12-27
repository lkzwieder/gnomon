// Reports only the active tab's host to gnomon through its native host.
// URLs, paths, titles and query strings never leave the browser.
const HOST_NAME = 'com.gnomon.browser';

let port = null;

function connectHost() {
  if (port) return port;
  try {
    port = chrome.runtime.connectNative(HOST_NAME);
    port.onDisconnect.addListener(() => {
      void chrome.runtime.lastError;
      port = null;
    });
    port.onMessage.addListener(() => {});
  } catch (e) {
    port = null;
  }
  return port;
}

function hostOf(url) {
  try {
    const u = new URL(url);
    if (u.protocol !== 'http:' && u.protocol !== 'https:') return '';
    let host = u.hostname.toLowerCase();
    if (host.startsWith('www.')) host = host.slice(4);
    if (u.port && (host === 'localhost' || host === '127.0.0.1' || host === '::1' || host === '[::1]'))
      host += ':' + u.port;
    return host;
  } catch (e) {
    return '';
  }
}

function sendSite(site) {
  const p = connectHost();
  if (!p) return;
  try {
    p.postMessage({ site });
  } catch (e) {
    port = null;
    const again = connectHost();
    if (again) {
      try { again.postMessage({ site }); } catch (e2) { port = null; }
    }
  }
}

function reportFocusedTab() {
  chrome.windows.getLastFocused({ populate: false }, (win) => {
    if (chrome.runtime.lastError || !win || !win.focused) return;
    chrome.tabs.query({ active: true, windowId: win.id }, (tabs) => {
      if (chrome.runtime.lastError) return;
      const tab = tabs && tabs[0];
      sendSite(tab ? hostOf(tab.url) : '');
    });
  });
}

chrome.tabs.onActivated.addListener(() => reportFocusedTab());
chrome.tabs.onUpdated.addListener((tabId, changeInfo, tab) => {
  if (changeInfo.url || changeInfo.status === 'complete') reportFocusedTab();
});
chrome.windows.onFocusChanged.addListener((windowId) => {
  if (windowId !== chrome.windows.WINDOW_ID_NONE) reportFocusedTab();
});
chrome.alarms.create('gnomon-heartbeat', { periodInMinutes: 1 });
chrome.alarms.onAlarm.addListener(() => reportFocusedTab());
chrome.runtime.onStartup.addListener(() => reportFocusedTab());
chrome.runtime.onInstalled.addListener(() => reportFocusedTab());
reportFocusedTab();
