/* ============================================================
   theme.js — light/dark theme switcher (top-right button).
   Light (default) = the 2020 pink→sand redesign.
   Dark            = the 2014 navy-blue homepage.
   Choice persists in localStorage. Include this in <head>.
   ============================================================ */
(function () {
  'use strict';
  var KEY = 'ladrefino-theme';
  var root = document.documentElement;

  function current() {
    try { return localStorage.getItem(KEY) === 'dark' ? 'dark' : 'light'; }
    catch (e) { return 'light'; }
  }
  function apply(t) {
    root.classList.toggle('dark', t === 'dark');
    var btn = document.querySelector('.theme-toggle');
    if (btn) btn.textContent = t === 'dark' ? '☀ Light mode' : '☾ Dark mode';
  }

  apply(current());

  document.addEventListener('DOMContentLoaded', function () {
    /* set the theme before anything paints */
    if (current() === 'dark') root.classList.add('dark');

    /* inject the toggle button, top-right, on every page */
    var btn = document.createElement('button');
    btn.className = 'theme-toggle';
    btn.type = 'button';
    btn.setAttribute('aria-label', 'Switch between light and dark theme');
    btn.addEventListener('click', function () {
      var next = root.classList.contains('dark') ? 'light' : 'dark';
      try { localStorage.setItem(KEY, next); } catch (e) {}
      apply(next);
    });
    document.body.appendChild(btn);
    apply(current());
  });
})();
