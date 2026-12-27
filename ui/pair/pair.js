/*
 * Pairing page: pair.request → the device shows a code → pair.confirm → the
 * client token is kept in this browser (HepEndpoint.CLIENT_KEY) and the page
 * returns to ?next=. Talks over a ?pair=1 WebSocket, which reaches nothing else.
 */
(function () {
  'use strict';

  const I18n = window.HepI18n;
  I18n.init();
  I18n.applyDom();
  const { t } = I18n;
  const Endpoint = window.HepEndpoint;
  const $ = (id) => document.getElementById(id);
  const TIMEOUT_MS = 8000;

  document.title = t('pair.pageTitle');
  $('name').value = t('pair.defaultName');

  function status(text, kind) {
    const box = $('status');
    box.textContent = text;
    box.className = 'status' + (kind ? ' ' + kind : '');
  }

  // One request on a fresh pairing connection: the reply, or a rejected promise.
  function ask(message) {
    return new Promise((resolve, reject) => {
      const scheme = location.protocol === 'https:' ? 'wss://' : 'ws://';
      const ws = new WebSocket(scheme + location.host + '/?pair=1');
      const timer = setTimeout(() => { ws.close(); reject({ code: 'disconnected' }); }, TIMEOUT_MS);
      ws.onopen = () => ws.send(JSON.stringify(Object.assign({ id: 1 }, message)));
      ws.onmessage = (e) => {
        clearTimeout(timer);
        ws.close();
        const reply = JSON.parse(e.data);
        if (reply.type === 'ack') resolve(reply); else reject(reply);
      };
      ws.onerror = () => { clearTimeout(timer); reject({ code: 'disconnected' }); };
    });
  }

  const reason = (e) => t('pair.errors.' + ((e && e.code) || 'disconnected'));

  $('ask').onsubmit = async (event) => {
    event.preventDefault();
    const button = $('ask').querySelector('button');
    button.disabled = true;
    status(t('pair.asking'));
    try {
      await ask({ type: 'pair.request', name: $('name').value.trim() });
      $('confirm').hidden = false;
      $('code').focus();
      status('');
    } catch (e) {
      status(reason(e), 'error');
    } finally {
      button.disabled = false;
    }
  };

  $('confirm').onsubmit = async (event) => {
    event.preventDefault();
    const code = $('code').value.trim();
    if (!/^\d{6}$/.test(code)) return status(t('pair.errors.wrong_code'), 'error');
    try {
      const reply = await ask({ type: 'pair.confirm', code });
      window.localStorage.setItem(Endpoint.CLIENT_KEY, reply.client);
      status(t('pair.done'), 'ok');
      location.assign(Endpoint.nextUrl(location.search));
    } catch (e) {
      status(reason(e), 'error');
      if (e && ['expired', 'no_pairing', 'locked', 'closed'].includes(e.code)) $('confirm').hidden = true;
    }
  };
})();
