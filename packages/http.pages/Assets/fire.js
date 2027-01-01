// The script of the pages of http.pages (docs/networking/http.md, "Pages"): sends the events of the page over a WebSocket, applies the answers.
(function () {
    'use strict';
    var me = document.currentScript.dataset.circuit, root = document.getElementById('fire-root');
    var dialogs = document.getElementById('fire-dialogs'), floats = document.getElementById('fire-floats');
    var ROW = 26, GRID = 120;

    // ---- the connection ----
    var ws = null, queue = [], opened = false, over = false, tries = 0, beat = 0;
    function raw(m) { if (ws && ws.readyState == 1) { ws.send(JSON.stringify(m)); return true } return false }
    function send(m) {
        if (raw(m) || over) { return }
        // before the first connection everything waits; without one later only texts do (a click of a page that does not answer is not kept)
        if (m.k == 'input') { queue = queue.filter(function (o) { return o.k != 'input' || o.e != m.e }) }
        if (!opened || m.k == 'input') { queue.push(m) }
    }
    function look() { raw({ e: -1, k: 'look', dark: matchMedia('(prefers-color-scheme: dark)').matches, w: innerWidth, h: innerHeight }) }
    function bar(text, wait) {
        var b = document.getElementById('fire-bar');
        if (text === undefined) { if (b) { b.remove() } return }
        if (!b) { b = document.createElement('div'); b.id = 'fire-bar'; b.setAttribute('role', 'alert'); document.body.appendChild(b) }
        b.className = wait ? 'f-wait' : ''; b.textContent = text + ' ';
        if (!wait) { var a = document.createElement('a'); a.href = location.href; a.textContent = 'Reload'; b.appendChild(a) }
    }
    function connect() {
        ws = new WebSocket((location.protocol == 'https:' ? 'wss://' : 'ws://') + location.host + '/_fire/ws?c=' + me);
        ws.onopen = function () {
            opened = true; tries = 0; bar();
            look();
            queue.forEach(raw); queue = [];
            clearInterval(beat); beat = setInterval(function () { if (ws.readyState == 1) { ws.send('ping') } }, 25000); ws.send('ping');
        };
        ws.onmessage = function (m) { answer(JSON.parse(m.data)) };
        ws.onclose = function (ev) {
            clearInterval(beat);
            if (over) { return }
            // 4500: a handler of the page threw; 4404, 4401: the server no longer has the page (for this browser) - there is nothing to come back to
            if (ev.code == 4500) { over = true; bar('This page ended with an error.'); return }
            if (ev.code == 4404 || ev.code == 4401) { over = true; bar('This page has ended.'); return }
            tries++;
            if (tries > 1) { bar('The connection is lost, trying again ...', true) }
            setTimeout(connect, Math.min(5000, 250 * Math.pow(2, tries - 1)));
        };
    }
    addEventListener('pagehide', function () { over = true; ws.close(1000) });
    addEventListener('pageshow', function (ev) { if (ev.persisted) { location.reload() } });
    matchMedia('(prefers-color-scheme: dark)').addEventListener('change', look);
    var sizing = 0; addEventListener('resize', function () { clearTimeout(sizing); sizing = setTimeout(look, 200) });

    // ---- helpers ----
    function own(el) { while (el && el.nodeType == 1 && !/^f\d+$/.test(el.id)) { el = el.parentElement } return el }
    function idOf(el) { el = own(el); return el ? +el.id.substring(1) : -1 }
    function byId(e) { return document.getElementById('f' + e) }
    function near(ev, sel) { return ev.target.closest ? ev.target.closest(sel) : null }
    function on(kind, f, capture) { document.addEventListener(kind, f, capture ? { capture: true, passive: false } : false) }
    function mods(ev) { return (ev.shiftKey ? 1 : 0) | (ev.ctrlKey ? 64 : 0) | (ev.altKey ? 256 : 0) | (ev.metaKey ? 1024 : 0) }
    function frag(html) { var t = document.createElement('template'); t.innerHTML = html; return t.content }
    // replaces a part of the page: the focus with its caret, unsent text and the scrolled places inside it stay
    function keep(where, change) {
        var a = document.activeElement, id = a && where.contains(a) && a.id, from, to, text, places = [];
        if (id && a.selectionStart !== undefined) { try { from = a.selectionStart; to = a.selectionEnd } catch (x) { } }
        if (id && pending(idOf(a))) { text = a.value }
        [].concat(where, Array.from(where.querySelectorAll('.f-list,.f-scroll'))).forEach(function (el) { if (el.id && (el.scrollTop || el.scrollLeft)) { places.push([el.id, el.scrollTop, el.scrollLeft]) } });
        // (the browser says that the replaced element lost the focus: it did not)
        var was = quiet; quiet = true; try { change() } finally { quiet = was }
        places.forEach(function (p) { var el = document.getElementById(p[0]); if (el) { el.scrollTop = p[1]; el.scrollLeft = p[2] } });
        var b = id && document.getElementById(id);
        if (id && !b) { lastFocus = -1 }
        if (b && b !== document.activeElement) {
            quiet = true; b.focus({ preventScroll: true }); quiet = false;
            if (text !== undefined) { b.value = text }
            if (from !== undefined && from !== null) { try { b.setSelectionRange(from, to) } catch (x) { } }
        }
    }
    var quiet = false;

    // ---- answers ----
    function answer(d) {
        if (d.look !== undefined) { document.getElementById('fire-look').textContent = d.look }
        if (d.title !== undefined) { document.title = d.title }
        if (d.html !== undefined) { keep(root, function () { root.innerHTML = d.html }); fresh(root) }
        (d.patches || []).forEach(function (p) {
            var el = byId(p.e); if (!el) { return }
            if (p.html !== undefined) {
                keep(el.parentElement, function () { el.replaceWith(frag(p.html)) }); el = byId(p.e); if (el) { fresh(el) }
            } else { apply(el, p) }
        });
        if (d.dialogs !== undefined) {
            keep(dialogs, function () { dialogs.innerHTML = d.dialogs }); fresh(dialogs);
            var all = dialogs.children, top = all[all.length - 1]; root.inert = !!top;
            for (var i = 0; i < all.length; i++) { all[i].inert = all[i] !== top }
            if (top && !top.contains(document.activeElement)) { var f = top.querySelector('.f-dbody button:enabled,.f-dbody input:enabled,.f-dbody select,.f-dbody textarea'); if (f) { f.focus() } }
        }
        if (d.floats !== undefined) {
            floats.innerHTML = d.floats; fresh(floats);
            floats.querySelectorAll('.f-float').forEach(function (f) {
                var o = byId(f.dataset.o), r = o ? o.getBoundingClientRect() : { left: 0, top: 0 };
                place(f, r.left + +f.dataset.x, r.top + +f.dataset.y);
            });
        }
        if (d.menu !== undefined) {
            closeCtx(); var c = document.createElement('div'); c.className = 'f-ctx'; c.dataset.e = d.menu.e; c.innerHTML = '<div class="f-pop">' + d.menu.html + '</div>';
            document.body.appendChild(c); place(c, d.menu.x, d.menu.y);
        }
        if (d.focus !== undefined) {
            var t = byId(d.focus);
            if (t) { lastFocus = d.focus; var c2 = t.matches('input,button,textarea,select,[tabindex]') ? t : t.querySelector('input,button,textarea,select,[tabindex]'); if (!t.contains(document.activeElement)) { (c2 || t).focus() } }
        }
        (d.js || []).forEach(runJs);
        if (typeof d.go == 'string' && /^(\/(?![\/\\])|\?|#|https?:\/\/)/i.test(d.go)) { location.href = d.go }
    }
    function place(el, x, y) {
        el.style.left = Math.max(0, Math.min(x, innerWidth - el.offsetWidth - 4)) + 'px';
        el.style.top = Math.max(0, Math.min(y, innerHeight - el.offsetHeight - 4)) + 'px';
    }
    function fresh(where) {
        where.querySelectorAll('canvas[data-ops]').forEach(function (c) { try { play(c, JSON.parse(c.dataset.ops)) } catch (x) { } });
        if (where.matches('[data-k=grid]')) { grid(where) }
        where.querySelectorAll('[data-k=grid]').forEach(grid);
    }
    function row(i, html, sel) { var r = document.createElement('div'); r.className = 'f-row' + (i == sel ? ' f-sel' : ''); r.dataset.i = i; r.innerHTML = html; return r }
    function rows(el, p) {
        var isGrid = el.dataset.k == 'grid', box = isGrid ? el.querySelector('.f-rows') : el, first = p.first || 0;
        var head = el.querySelector('.f-head'); if (head && p.head !== undefined && head.innerHTML != p.head) { head.innerHTML = p.head }
        var moved = el._sel !== p.sel; el._sel = p.sel;
        keep(el, function () {
            var old = Array.from(box.children).filter(function (r) { return r !== head });
            p.rows.forEach(function (html, k) {
                var r = old[k], i = first + k;
                if (r && r._html === html) { r.dataset.i = i; r.className = 'f-row' + (i == p.sel ? ' f-sel' : ''); return }
                var n = row(i, html, p.sel); n._html = html;
                if (r) { r.replaceWith(n) } else { box.appendChild(n) }
            });
            for (var k = p.rows.length; k < old.length; k++) { old[k].remove() }
            if (isGrid) { box.dataset.first = first; box.dataset.count = p.count; grid(el) }
        });
        if (!moved || p.sel < 0) { return }
        var s = el.querySelector('.f-sel');
        if (s) { s.scrollIntoView({ block: 'nearest', inline: 'nearest' }) } else if (isGrid) { el.scrollTop = p.sel * ROW }
    }
    // a table shows a window of its rows at their places; scrolling near the end of it asks for another one
    function grid(el) { var b = el.querySelector('.f-rows'); b.style.paddingTop = b.dataset.first * ROW + 'px'; b.style.height = b.dataset.count * ROW + 'px'; b.style.minWidth = 'max-content' }
    var scrolling = 0;
    on('scroll', function (ev) {
        var el = ev.target; if (!el.dataset || el.dataset.k != 'grid') { return }
        var b = el.querySelector('.f-rows'), n = +b.dataset.count; if (n <= GRID) { return }
        clearTimeout(scrolling); scrolling = setTimeout(function () {
            var a = Math.floor(el.scrollTop / ROW), z = a + Math.ceil(el.clientHeight / ROW), first = +b.dataset.first;
            if ((a < first + 10 && first > 0) || (z > first + GRID - 10 && first + GRID < n)) { send({ e: idOf(el), k: 'scroll', v: Math.max(0, a - 40) }) }
        }, 60);
    }, true);
    function pending(e) { return timers[e] !== undefined || queue.some(function (m) { return m.e == e && m.k == 'input' }) }
    function apply(el, p) {
        var k = el.dataset.k, kind = el.dataset.kind, i;
        if (p.t !== undefined) {
            if (k == 'input') { if (el.value !== p.t && !pending(p.e) && (p.q || 0) >= (sent[p.e] || 0)) { el.value = p.t } }
            else if (kind == 'check' || k == 'stepper') { el.querySelector('span').textContent = p.t }
            else if (k == 'click') { if (!el.classList.contains('f-tpl')) { (el.querySelector('.f-btext') || el).textContent = p.t } }
            else if (el.classList.contains('f-label') || el.classList.contains('f-run')) { el.textContent = p.t }
        }
        if (p.c !== undefined) { i = el.querySelector('input'); if (i) { i.checked = p.c } }
        if (p.v !== undefined) { el.hidden = !p.v }
        if (p.n !== undefined) {
            el.classList.toggle('f-off', !p.n);
            if (/^(BUTTON|INPUT|SELECT|TEXTAREA)$/.test(el.tagName)) { el.disabled = !p.n }
            else if (kind) { el.querySelectorAll('input').forEach(function (d) { d.disabled = !p.n }) }
        }
        if (p.rows !== undefined) { rows(el, p) }
        else if (p.sel !== undefined) {
            if (el.tagName == 'SELECT') { el.value = p.sel } else { el.querySelectorAll('input').forEach(function (r) { r.checked = r.value == p.sel }) }
        }
        if (p.val !== undefined) { i = el.querySelector('input'); if (sliding !== i) { i.value = p.val } var v = el.querySelector('.f-val'); if (v) { v.textContent = p.txt } }
        if (p.pct !== undefined) { el.classList.toggle('f-busy', p.pct < 0); el.querySelector('i').style.width = (p.pct < 0 ? 30 : p.pct) + '%'; el.querySelector('span').textContent = p.txt }
        if (p.prev !== undefined) { el.children[0].disabled = !p.prev || !p.n; el.children[2].disabled = !p.next || !p.n }
        if (p.menu !== undefined) { el.innerHTML = p.menu }
        if (p.img !== undefined) { el.src = p.img }
        if (p.ops !== undefined) { play(el, p.ops) }
        if (p.s !== undefined) { el.style.cssText = p.s }
        if (p.fg !== undefined) { el.style.color = p.fg }
        if (p.bg !== undefined) { el.style.background = p.bg }
    }
    function runJs(j) {
        if (j.id < 0) { try { (0, eval)(j.code) } catch (x) { console.error(x) } return }
        var r; try { r = window[j.fn].apply(window, j.args) } catch (x) { send({ k: 'js', e: -1, id: j.id }); return }
        Promise.resolve(r).then(function (v) { send({ k: 'js', e: -1, id: j.id, v: v }) }, function () { send({ k: 'js', e: -1, id: j.id }) });
    }

    // ---- clicks ----
    var lastRow = '', rowTime = 0;
    on('click', function (ev) {
        var t, r;
        if ((t = near(ev, '[data-dclose]'))) { send({ e: -1, k: 'dclose', v: +t.dataset.dclose }); return }
        // (a button in a row: the row first, so that its handler finds it selected)
        if ((r = near(ev, '.f-row'))) {
            var list = r.closest('.f-list'), cell = near(ev, '.f-cell');
            if (!near(ev, '.f-edit')) {
                // (a double click is counted here: the answer to the first click may have replaced the row, then the browser sees two single ones)
                var m = { e: idOf(list), k: near(ev, '.f-tree .f-tog') ? 'toggle' : 'select', v: +r.dataset.i, c: cell && cell.dataset.c ? +cell.dataset.c : -1 }, key = [m.e, m.v, m.c].join();
                if (m.k == 'select' && key == lastRow && ev.timeStamp - rowTime < 450 && !near(ev, 'button,input,select,textarea')) { m.k = 'activate'; lastRow = '' } else { lastRow = key; rowTime = ev.timeStamp }
                send(m);
            }
        }
        if ((t = near(ev, '.f-tpl[data-k=flip]'))) { send({ e: idOf(t), k: 'flip' }) }
        else if ((t = near(ev, '[data-k=click]'))) { flush(); send({ e: idOf(t), k: 'click' }) }
        else if ((t = near(ev, '.f-stepper>button'))) { send({ e: idOf(t), k: 'step', v: +t.dataset.d }) }
        else if ((t = near(ev, '.f-tab'))) { send({ e: idOf(t), k: near(ev, '.f-tclose') ? 'tabclose' : near(ev, '.f-tpin') ? 'tabpin' : 'tab', v: +t.dataset.i }) }
        else if ((t = near(ev, '.f-head .f-cell')) && !gripped) { send({ e: idOf(t), k: 'sort', v: +t.dataset.c, c: +t.dataset.c }) }
        gripped = false;
        if ((t = near(ev, '.f-mtitle'))) { var m = t.parentElement, was = m.classList.contains('open'); closeMenus(); if (!was) { m.classList.add('open') } return }
        if ((t = near(ev, '.f-mi'))) {
            if (!t.classList.contains('f-sub') && !t.classList.contains('f-dis')) {
                var c = t.closest('.f-ctx');
                if (c) { send({ e: +c.dataset.e, k: 'cmenu', v: t.dataset.p }) } else { send({ e: idOf(t), k: 'menu', v: t.dataset.p }) }
                closeMenus();
            }
            return;
        }
        closeMenus();
    });
    function closeCtx() { var c = document.querySelector('.f-ctx'); if (c) { c.remove() } }
    function closeMenus() { document.querySelectorAll('.f-menu.open').forEach(function (m) { m.classList.remove('open') }); closeCtx() }
    on('mouseover', function (ev) { var t = near(ev, '.f-mtitle'); if (t && document.querySelector('.f-menu.open') && !t.parentElement.classList.contains('open')) { closeMenus(); t.parentElement.classList.add('open') } });
    on('contextmenu', function (ev) { var t = near(ev, '[data-cm]'); if (t) { ev.preventDefault(); closeCtx(); send({ e: idOf(t), k: 'ctx', x: Math.round(ev.clientX), y: Math.round(ev.clientY) }) } });

    // ---- values ----
    var timers = {}, sent = {}, sliding = null, slid = 0, lastSlide = 0;
    function text(t) { var e = idOf(t); clearTimeout(timers[e]); delete timers[e]; sent[e] = (sent[e] || 0) + 1; send({ e: e, k: 'input', v: t.value, q: sent[e] }) }
    function flush() { Object.keys(timers).forEach(function (e) { var t = byId(e); if (t) { text(t) } else { clearTimeout(timers[e]); delete timers[e] } }) }
    on('input', function (ev) {
        var t = ev.target, e = idOf(t);
        if (t.dataset.k == 'input') { clearTimeout(timers[e]); timers[e] = setTimeout(function () { text(t) }, 150) }
        else if (t.dataset.k == 'slide') {
            sliding = t; clearTimeout(slid);
            var go = function () { lastSlide = Date.now(); send({ e: e, k: 'slide', v: +t.value }) };
            if (Date.now() - lastSlide > 60) { go() } else { slid = setTimeout(go, 60) }
        }
    });
    on('change', function (ev) {
        var t = ev.target, e = idOf(t);
        if (t.dataset.k == 'check') { send({ e: e, k: 'check', v: t.checked }) }
        else if (t.dataset.k == 'choose') { send({ e: e, k: 'choose', v: +t.value }) }
        else if (t.dataset.k == 'slide') { clearTimeout(slid); sliding = null; send({ e: e, k: 'slide', v: +t.value }) }
    });

    // ---- focus and keys ----
    var lastFocus = -1;
    on('focusin', function (ev) { var e = idOf(ev.target); if (e !== lastFocus) { lastFocus = e; if (!quiet) { send({ e: e, k: 'focus' }) } } });
    on('focusout', function (ev) { if (quiet || !ev.target.isConnected) { return } flush(); if (!ev.relatedTarget && document.hasFocus() && lastFocus !== -1) { lastFocus = -1; send({ e: -1, k: 'focus' }) } });
    var keys = { Enter: 13, Escape: 27, Backspace: 8, Delete: 127, ' ': 32, ArrowRight: 1073741903, ArrowLeft: 1073741904, ArrowDown: 1073741905, ArrowUp: 1073741906, Home: 1073741898, End: 1073741901, PageUp: 1073741899, PageDown: 1073741902, Insert: 1073741897 };
    on('keydown', function (ev) {
        var t = ev.target, k = ev.key, code = keys[k], short = ev.ctrlKey || ev.metaKey || ev.altKey;
        if (k == 'Escape') { closeMenus() }
        if (/^F([1-9]|1[0-2])$/.test(k)) { code = 1073741881 + (+k.substring(1)) }
        if (t.dataset && t.dataset.k == 'paint' && !short && k.length == 1) { ev.preventDefault(); send({ e: idOf(t), k: 'text', v: k }); if (code === undefined) { return } }
        if (code === undefined && short && k.length == 1) { code = k.toLowerCase().charCodeAt(0) }
        if (code === undefined) { return }
        var native = /^(SELECT|TEXTAREA)$/.test(t.tagName) || t.tagName == 'INPUT' && t.type != 'checkbox', edit = short && k.length == 1 && 'acvxyz'.indexOf(k.toLowerCase()) >= 0;
        if (native && !(code == 27 || code == 13 && t.dataset.k == 'input' && (t.tagName == 'INPUT' || t.dataset.one) || short && !edit && k.length == 1 || k.charAt(0) == 'F' && k.length > 1 || (code == 1073741905 || code == 1073741906) && t.getAttribute('autocomplete') == 'off' && floats.firstChild)) { return }
        if (t.dataset.one && code == 13) { ev.preventDefault() }
        if (short && k.length == 1 && !edit) { ev.preventDefault() }
        if ((t.tagName == 'BUTTON' || t.type == 'checkbox') && (code == 13 || code == 32)) { return }
        flush();
        if (/^(list|grid|tabs|stepper|paint)$/.test(t.dataset && t.dataset.k) && (code == 32 || code > 1073741896)) { ev.preventDefault() }
        send({ e: idOf(t), k: 'key', key: code, mod: mods(ev) });
    });

    // ---- the pointer ----
    var hovered = null, pressed = null, over2 = null, drawing = null, moved = 0, gripped = false;
    function at(ev, t) { var r = t.getBoundingClientRect(), w = t.width && t.dataset.k == 'draw' ? t.width / r.width : 1, h = t.height && t.dataset.k == 'draw' ? t.height / r.height : 1; return { x: Math.round((ev.clientX - r.left) * w), y: Math.round((ev.clientY - r.top) * h) } }
    function mouse(ev, t, what, more) { var p = at(ev, t), m = { e: idOf(t), k: 'mouse', t: what, x: p.x, y: p.y, b: ev.button + 1, n: ev.detail || 1 }; if (more) { m.d = more } send(m) }
    function ptr(ev, t, what, more) { var p = at(ev, t); send({ e: idOf(t), k: 'ptr', t: what, x: p.x, y: p.y, b: what == 'down' || what == 'up' ? ev.button + 1 : 0, mod: mods(ev), d: more || 0 }) }
    function hover(ev, t) {
        var h = t && t.closest ? t.closest('[data-hv]') : null, o = t && t.closest ? t.closest('[data-pt]') : null;
        if (h !== hovered) { if (hovered && hovered.isConnected) { send({ e: idOf(hovered), k: 'hover', v: false }) } hovered = h; if (h) { send({ e: idOf(h), k: 'hover', v: true }) } }
        if (o !== over2) { if (over2 && over2.isConnected) { ptr(ev, over2, 'leave') } over2 = o; if (o) { ptr(ev, o, 'enter') } }
    }
    on('pointerover', function (ev) { hover(ev, ev.target) });
    on('pointerout', function (ev) { var t = near(ev, '[data-k=paint]'); if (t && !drawing) { mouse(ev, t, 'leave') } });
    document.documentElement.addEventListener('mouseleave', function (ev) { hover(ev, null) });
    var clicks = 0, lastDown = 0;
    on('pointerdown', function (ev) {
        if (floats.firstChild && !floats.contains(ev.target)) { send({ e: -1, k: 'outside' }) }
        var t = ev.target, p = near(ev, '[data-pt]'), s = near(ev, '[data-pr]');
        if (s) { pressed = s; send({ e: idOf(s), k: 'press', v: true }) }
        if (p) { ptr(ev, p, 'down') }
        if (t.classList.contains('f-splitter') || t.classList.contains('f-grip')) { drag(ev, t); return }
        if (t.dataset && (t.dataset.k == 'draw' || t.dataset.k == 'paint')) {
            var now = Date.now(); clicks = now - lastDown < 400 ? clicks + 1 : 1; lastDown = now;
            drawing = t; t.setPointerCapture(ev.pointerId); var q = at(ev, t);
            if (t.tabIndex >= 0) { t.focus() }
            send({ e: idOf(t), k: 'mouse', t: 'down', x: q.x, y: q.y, b: ev.button + 1, n: clicks }); ev.preventDefault();
        }
    });
    on('pointermove', function (ev) {
        var t = ev.target, p = near(ev, '[data-pt]'), d = drawing || (t.dataset && t.dataset.k == 'paint' ? t : null), n = Date.now();
        if ((!p && !d) || n - moved < 30) { return }
        moved = n; if (d) { mouse(ev, d, 'move') } if (p) { ptr(ev, p, 'move') }
    });
    function up(ev) {
        var p = near(ev, '[data-pt]');
        if (pressed) { if (pressed.isConnected) { send({ e: idOf(pressed), k: 'press', v: false }) } pressed = null }
        if (p) { ptr(ev, p, 'up') }
        if (drawing) { mouse(ev, drawing, 'up'); drawing = null }
    }
    on('pointerup', up); on('pointercancel', up);
    on('wheel', function (ev) {
        var p = near(ev, '[data-pt]'), t = ev.target, step = ev.deltaY < 0 ? 1 : ev.deltaY > 0 ? -1 : 0; if (!step) { return }
        if (p) { ptr(ev, p, 'wheel', step) }
        if (t.dataset && t.dataset.k == 'paint' && t.tabIndex >= 0) { ev.preventDefault(); mouse(ev, t, 'wheel', step) }
    }, true);
    // the splitter of a SplitPanel and the edge of a table's column follow the pointer; the server hears of the end
    function drag(ev, t) {
        ev.preventDefault(); t.setPointerCapture(ev.pointerId); t.classList.add('f-drag');
        var grip = t.classList.contains('f-grip'), box = grip ? t.parentElement : t.previousElementSibling, whole = t.parentElement;
        var flat = grip || getComputedStyle(whole).flexDirection == 'row', side = flat ? 'width' : 'height', from = flat ? ev.clientX : ev.clientY, size = box.getBoundingClientRect()[side], now = size;
        function move(e) { now = Math.max(grip ? 10 : 0, Math.round(size + (flat ? e.clientX : e.clientY) - from)); box.style[side] = now + 'px' }
        function end() {
            t.removeEventListener('pointermove', move); t.removeEventListener('pointerup', end); t.removeEventListener('pointercancel', end); t.classList.remove('f-drag');
            if (grip) { gripped = true; setTimeout(function () { gripped = false }, 50); send({ e: idOf(t), k: 'width', c: +box.dataset.c, v: now }) }
            else { send({ e: idOf(t), k: 'split', v: Math.round(box.getBoundingClientRect()[side]), of: Math.round(whole.getBoundingClientRect()[side]) }) }
        }
        t.addEventListener('pointermove', move); t.addEventListener('pointerup', end); t.addEventListener('pointercancel', end);
    }

    // ---- the drawing calls of a canvas (browser.Vector) ----
    function col(c) { return 'rgba(' + (c & 255) + ',' + ((c >>> 8) & 255) + ',' + ((c >>> 16) & 255) + ',' + (((c >>> 24) & 255) / 255) + ')' }
    function pts(x, a, closed) { x.beginPath(); for (var i = 0; i + 1 < a.length; i += 2) { if (i == 0) { x.moveTo(a[i] + .5, a[i + 1] + .5) } else { x.lineTo(a[i] + .5, a[i + 1] + .5) } } if (closed) { x.closePath() } }
    function rr(x, a, b, w, h, r) { r = Math.min(r, w / 2, h / 2); x.beginPath(); x.moveTo(a + r, b); x.arcTo(a + w, b, a + w, b + h, r); x.arcTo(a + w, b + h, a, b + h, r); x.arcTo(a, b + h, a, b, r); x.arcTo(a, b, a + w, b, r); x.closePath() }
    function play(cv, ops) {
        var x = cv.getContext('2d'); x.setTransform(1, 0, 0, 1, 0, 0); x.save();
        ops.forEach(function (o) {
            var k = o[0], n = o.length;
            if (k == 'c') { x.save(); x.setTransform(1, 0, 0, 1, 0, 0); x.clearRect(0, 0, cv.width, cv.height); x.fillStyle = col(o[1]); x.fillRect(0, 0, cv.width, cv.height); x.restore() }
            else if (k == 'fa') { x.fillStyle = col(o[2]); x.fillRect(0, 0, cv.width, cv.height) }
            else if (k == 'fr') { x.fillStyle = col(o[5]); x.fillRect(o[1], o[2], o[3], o[4]) }
            else if (k == 'fe') { x.fillStyle = col(o[5]); x.beginPath(); x.ellipse(o[1] + .5, o[2] + .5, o[3] + .5, o[4] + .5, 0, 0, 7); x.fill() }
            else if (k == 'fp') { x.fillStyle = col(o[2]); pts(x, o[1], 1); x.fill('evenodd') }
            else if (k == 'frr') { x.fillStyle = col(o[6]); rr(x, o[1], o[2], o[3], o[4], o[5]); x.fill() }
            else if (k == 'dl' || k == 'dr' || k == 'de' || k == 'ds' || k == 'drr' || k == 'dp') {
                x.strokeStyle = col(o[n - 2]); x.lineWidth = o[n - 1];
                if (k == 'dl') { x.beginPath(); x.moveTo(o[1] + .5, o[2] + .5); x.lineTo(o[3] + .5, o[4] + .5); x.stroke() }
                else if (k == 'dr') { x.strokeRect(o[1] + .5, o[2] + .5, o[3] - 1, o[4] - 1) }
                else if (k == 'de') { x.beginPath(); x.ellipse(o[1] + .5, o[2] + .5, o[3], o[4], 0, 0, 7); x.stroke() }
                else if (k == 'ds') { pts(x, o[1], o[2]); x.stroke() }
                else if (k == 'drr') { rr(x, o[1] + .5, o[2] + .5, o[3] - 1, o[4] - 1, o[5]); x.stroke() }
                else { x.fillStyle = col(o[3]); var s = Math.max(1, o[4]); x.fillRect(o[1] - (s >> 1), o[2] - (s >> 1), s, s) }
            }
            else if (k == 't') {
                x.font = (o[8] ? 'bold ' : '') + o[6] + 'px ' + (o[7] ? 'monospace' : 'sans-serif'); x.textBaseline = 'top';
                if (o[5] != -1) { x.fillStyle = col(o[5]); x.fillRect(o[1], o[2], x.measureText(o[3]).width, o[6]) }
                x.fillStyle = col(o[4]); x.fillText(o[3], o[1], o[2]);
            }
            else if (k == 'clip') { x.restore(); x.save(); x.beginPath(); x.rect(o[1], o[2], o[3], o[4]); x.clip() }
            else if (k == 'noclip') { x.restore(); x.save() }
        });
        x.restore();
    }
    fresh(root);
    connect();
})();
