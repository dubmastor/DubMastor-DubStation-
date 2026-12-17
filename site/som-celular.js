// Dub Station · som no celular. Carregar ANTES de qualquer outro script da página.
// 1. iPhone no silencioso: põe a página na categoria "player de música" (audioSession, iOS 17+, e um <audio> mudo em loop).
// 2. O celular só libera o som ao SOLTAR o dedo: tenta ligar os AudioContext da página em todo gesto até rodarem.
// 3. Depois de ligação ou troca de app (estado 'interrupted'), religa; se não voltar, mostra um botão.
(() => {
  const Native = window.AudioContext || window.webkitAudioContext;
  if (!Native || window.SomCelular) return;
  const IOS = /iP(hone|ad|od)/.test(navigator.userAgent) || (navigator.platform === 'MacIntel' && navigator.maxTouchPoints > 1);
  const list = [], off = new WeakSet();          // off: desligados de propósito pela página (botão POWER)
  let keeper = null, mic = [], fails = 0, bar = null;
  const session = (t) => { try { if (navigator.audioSession) navigator.audioSession.type = t; } catch (e) {} };
  const micOn = () => mic.some((t) => t.readyState === 'live');
  const blocked = () => list.filter((c) => c.state !== 'running' && c.state !== 'closed' && !off.has(c));
  session('playback');

  const Wrapped = new Proxy(Native, { construct(T, args, NT) {
    const c = Reflect.construct(T, args, NT === Wrapped ? T : NT), sus = c.suspend, res = c.resume;
    c.suspend = function () { off.add(c); return sus.call(c); };
    c.resume = function () { off.delete(c); return res.call(c); };
    c.addEventListener('statechange', () => setTimeout(paint, 400));
    list.push(c); setTimeout(paint, 700);
    return c;
  } });
  window.AudioContext = Wrapped; if (window.webkitAudioContext) window.webkitAudioContext = Wrapped;

  function silence() {                            // 1 s de silêncio em WAV
    const n = 8000, b = new Uint8Array(44 + n).fill(128), v = new DataView(b.buffer), w = (o, t) => { for (let i = 0; i < t.length; i++) b[o + i] = t.charCodeAt(i); };
    w(0, 'RIFF'); v.setUint32(4, 36 + n, true); w(8, 'WAVEfmt '); v.setUint32(16, 16, true); v.setUint16(20, 1, true); v.setUint16(22, 1, true);
    v.setUint32(24, n, true); v.setUint32(28, n, true); v.setUint16(32, 1, true); v.setUint16(34, 8, true); w(36, 'data'); v.setUint32(40, n, true);
    return URL.createObjectURL(new Blob([b], { type: 'audio/wav' }));
  }
  function keep() {
    if (!IOS || micOn()) return;
    if (mic.length) { mic = []; session('playback'); }       // o microfone foi solto: volta a categoria
    if (!keeper) { keeper = new Audio(silence()); keeper.loop = true; keeper.setAttribute('playsinline', ''); }
    if (keeper.paused) keeper.play().catch(() => {});
  }
  function wake() { for (const c of blocked()) c.resume().catch(() => {}); }
  function gesture() {
    keep(); if (!blocked().length) return;
    wake(); setTimeout(() => { fails = blocked().length ? fails + 1 : 0; paint(); }, 500);
  }
  for (const e of ['touchend', 'pointerup', 'click', 'keydown']) window.addEventListener(e, gesture, { capture: true, passive: true });
  document.addEventListener('visibilitychange', () => { if (document.hidden) { if (keeper) keeper.pause(); } else { wake(); setTimeout(paint, 400); } });
  window.addEventListener('pageshow', () => { wake(); setTimeout(paint, 400); });

  // a categoria 'playback' não deixa gravar: com o microfone aberto, usa 'play-and-record'
  const md = navigator.mediaDevices;
  if (md && md.getUserMedia) {
    const gum = md.getUserMedia.bind(md);
    md.getUserMedia = async (c) => {
      if (!c || !c.audio) return gum(c);
      session('play-and-record'); if (keeper) keeper.pause();
      try { const s = await gum(c); mic.push(...s.getAudioTracks()); return s; } catch (e) { if (!micOn()) session('playback'); throw e; }
    };
  }

  function paint() {
    const on = blocked().length > 0;
    if (!bar) {
      if (!on || !document.body) return;
      bar = document.createElement('button'); bar.type = 'button'; bar.id = 'somCelular';
      bar.style.cssText = 'position:fixed;left:12px;right:12px;bottom:calc(12px + env(safe-area-inset-bottom));z-index:99999;max-width:480px;margin:0 auto;padding:15px;border:2px solid #0b5a26;border-radius:10px;background:#12813b;color:#fff;font:800 15px/1.2 system-ui,sans-serif;letter-spacing:.06em;box-shadow:0 6px 20px rgba(0,0,0,.5)';
      bar.onclick = () => { if (fails > 2) location.reload(); };      // ligar o som: o gesto acima já faz
      document.body.appendChild(bar);
    }
    bar.textContent = fails > 2 ? '🔊 O SOM TRAVOU · TOQUE PARA RECARREGAR' : '🔊 TOQUE AQUI PARA LIGAR O SOM';
    bar.style.display = on ? 'block' : 'none';
  }
  window.SomCelular = { list, blocked };
})();
