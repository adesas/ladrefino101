/* ============================================================
   ladrefino101.com — main.js
   - mobile nav
   - KO6ITO morse "transmit" animation (radio section)
   - footer year
   (theme switching lives in js/theme.js; the retro stylesheet
   handles all colors — the old scroll-gradient engine is gone)
   ============================================================ */

(function () {
  'use strict';

  /* ---------- mobile nav ---------- */
  const toggle = document.querySelector('.nav-toggle');
  const links = document.getElementById('navLinks');
  if (toggle && links) {
    toggle.addEventListener('click', () => {
      links.classList.toggle('open');
      toggle.setAttribute('aria-expanded', links.classList.contains('open'));
    });
    links.querySelectorAll('a').forEach(a => a.addEventListener('click', () => links.classList.remove('open')));
  }

  /* ---------- KO6ITO morse transmit loop ---------- */
  // K -.-   O ---   6 -....   I ..   T -   O ---
  const CODE = { K: '-.-', O: '---', 6: '-....', I: '..', T: '-', };
  const callsignEl = document.getElementById('morseRow');
  if (callsignEl) {
    const seq = ('KO6ITO').split('').flatMap(ch => (CODE[ch] || '').split(''));
    const spans = seq.map(sym => {
      const s = document.createElement('span');
      s.className = sym === '-' ? 'dash' : '';
      callsignEl.appendChild(s);
      return s;
    });
    let visible = true, i = 0;
    const io = new IntersectionObserver(es => es.forEach(e => visible = e.isIntersecting), { threshold: .2 });
    io.observe(callsignEl.parentElement || callsignEl);

    function tick() {
      if (visible) {
        spans.forEach(s => s.classList.remove('on'));
        spans[i % spans.length].classList.add('on');
      }
      const cur = seq[i % seq.length];
      i++;
      setTimeout(tick, cur === '-' ? 340 : 150); // dash ≈ 3 dots long
    }
    tick();
  }

  /* ---------- footer year ---------- */
  document.querySelectorAll('[data-year]').forEach(el => el.textContent = new Date().getFullYear());
})();
