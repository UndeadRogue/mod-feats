/* mod-feats talent calculator. Vanilla JS, no build step; data comes from data.js (tools/make_calculator.py). */
(function () {
    'use strict';

    var DATA = window.FEATS_DATA;
    var ICON_CDN = 'https://wow.zamimg.com/images/wow/icons/large/';
    var FALLBACK_ICON = 'inv_misc_questionmark';
    var LONG_PRESS_MS = 500;

    var $ = function (id) { return document.getElementById(id); };
    var els = {
        picker: $('class-picker'), grid: $('grid'), title: $('panel-title'), share: $('share-url'),
        copy: $('copy-link'), reset: $('reset'), level: $('level'), levelOut: $('level-out'),
        tooltip: $('tooltip'), movedBody: $('moved-body'), generated: $('generated'), dataLevel: $('data-level')
    };

    if (!DATA || !DATA.classes) {
        els.grid.textContent = 'data.js is missing: run modules/mod-feats/tools/make_calculator.py.';
        return;
    }

    var byKey = {};
    DATA.classes.forEach(function (c) { byKey[c.key] = c; });

    var state = {
        cls: DATA.classes[0],
        picks: {},          // class key -> [col+1 or 0 per row]
        level: 80
    };
    var tip = { cell: null, armed: null, mode: null };   // tooltip owner; armed = touch-selected cell

    function picksOf(cls) {
        if (!state.picks[cls.key]) {
            state.picks[cls.key] = cls.tiers.map(function () { return 0; });
        }
        return state.picks[cls.key];
    }

    /* ---------------------------------------------------------------- URL: #rogue-2.1.3 (0 = no pick) */
    function encodeHash() {
        var p = picksOf(state.cls);
        var any = p.some(function (x) { return x > 0; });
        return '#' + state.cls.key + (any ? '-' + p.join('.') : '');
    }

    function readHash() {
        var h = decodeURIComponent(location.hash.replace(/^#/, '')).toLowerCase();
        var m = /^([a-z]+(?:-[a-z]+)*)(?:-(\d(?:\.\d)*))?$/.exec(h);
        if (!m || !byKey[m[1]]) {
            return false;
        }
        var cls = byKey[m[1]];
        state.cls = cls;
        var p = cls.tiers.map(function () { return 0; });
        if (m[2]) {
            m[2].split('.').forEach(function (v, i) {
                var n = parseInt(v, 10);
                if (i < p.length && n >= 0 && n <= 3) {
                    p[i] = n;
                }
            });
        }
        state.picks[cls.key] = p;
        return true;
    }

    function shareUrl() {
        return location.href.replace(/#.*$/, '') + encodeHash();
    }

    function updateUrl() {
        var hash = encodeHash();
        if (location.hash !== hash) {
            try {
                history.replaceState(null, '', hash);
            } catch (e) {
                location.hash = hash;   // some file:// setups refuse replaceState
            }
        }
        els.share.value = shareUrl();
    }

    /* ---------------------------------------------------------------- icons */
    function iconImg(name, cls, alt) {
        var img = document.createElement('img');
        img.className = cls;
        img.alt = alt || '';
        img.decoding = 'async';
        img.src = ICON_CDN + name + '.jpg';
        img.addEventListener('error', function onErr() {
            if (img.dataset.fallback) {
                img.removeEventListener('error', onErr);
                img.removeAttribute('src');     // keeps the dark placeholder box
                return;
            }
            img.dataset.fallback = '1';
            img.src = ICON_CDN + FALLBACK_ICON + '.jpg';
        });
        return img;
    }

    /* ---------------------------------------------------------------- rendering */
    function renderPicker() {
        els.picker.textContent = '';
        DATA.classes.forEach(function (c) {
            var b = document.createElement('button');
            b.type = 'button';
            b.className = 'class-btn';
            b.style.setProperty('--cls', c.color);
            b.setAttribute('aria-pressed', String(c === state.cls));
            b.appendChild(iconImg(c.icon, '', ''));
            var s = document.createElement('span');
            s.textContent = c.name;
            b.appendChild(s);
            b.addEventListener('click', function () {
                state.cls = c;
                hideTooltip();
                renderAll();
            });
            els.picker.appendChild(b);
        });
    }

    function rowLocked(tier) {
        return state.level < tier.level;
    }

    function renderGrid() {
        var cls = state.cls;
        var picks = picksOf(cls);
        document.documentElement.style.setProperty('--cls', cls.color);
        els.title.textContent = cls.name + ' feats';
        els.grid.textContent = '';
        cls.tiers.forEach(function (tier, t) {
            var row = document.createElement('div');
            row.className = 'row' + (rowLocked(tier) ? ' locked' : '') + (picks[t] ? ' row-picked' : '');
            row.setAttribute('role', 'group');
            row.setAttribute('aria-label', 'Level ' + tier.level +
                (rowLocked(tier) ? ' (locked at level ' + state.level + ')' : ''));

            var head = document.createElement('div');
            head.className = 'row-head';
            head.innerHTML = '<span class="exp">Level</span><span class="lvl"></span>';
            head.lastChild.textContent = tier.level;
            row.appendChild(head);

            cls.feats[t].forEach(function (feat, c) {
                row.appendChild(featCell(feat, t, c, picks[t] === c + 1));
            });
            els.grid.appendChild(row);
        });
    }

    function featCell(feat, t, c, picked) {
        var b = document.createElement('button');
        b.type = 'button';
        b.className = 'feat';
        b.setAttribute('aria-pressed', String(picked));
        b.dataset.tier = t;
        b.dataset.col = c;
        b.setAttribute('aria-describedby', 'tooltip');

        var wrap = document.createElement('span');
        wrap.className = 'icon-wrap';
        wrap.appendChild(iconImg(feat.icon, 'icon', ''));
        if (feat.moved) {
            var badge = document.createElement('span');
            badge.className = 'badge';
            badge.textContent = 'T';
            badge.title = 'Moved from the ' + feat.moved.tree + ' talent tree';
            wrap.appendChild(badge);
        }
        b.appendChild(wrap);
        var name = document.createElement('span');
        name.className = 'name';
        name.textContent = feat.name;
        b.appendChild(name);
        attachEvents(b);
        return b;
    }

    function renderMoved() {
        var cls = state.cls;
        els.movedBody.textContent = '';
        if (!cls.moved.length) {
            var p = document.createElement('p');
            p.className = 'empty';
            p.textContent = 'No ' + cls.name + ' talents were moved.';
            els.movedBody.appendChild(p);
            return;
        }
        var table = document.createElement('table');
        table.innerHTML = '<thead><tr><th scope="col">Talent</th><th scope="col">Tree</th>' +
            '<th scope="col">Now the feat</th></tr></thead>';
        var tb = document.createElement('tbody');
        cls.moved.forEach(function (m) {
            var feat = findFeat(cls, m.id);
            var tr = document.createElement('tr');
            var td1 = document.createElement('td');
            if (feat) {
                td1.appendChild(iconImg(feat.icon, '', ''));
            }
            td1.appendChild(document.createTextNode(m.talent));
            var td2 = document.createElement('td');
            td2.textContent = m.tree;
            var td3 = document.createElement('td');
            td3.className = 'feat-link';
            td3.textContent = m.feat + (feat ? ' (level ' + cls.tiers[feat.t].level + ')' : '');
            tr.appendChild(td1);
            tr.appendChild(td2);
            tr.appendChild(td3);
            tb.appendChild(tr);
        });
        table.appendChild(tb);
        els.movedBody.appendChild(table);
    }

    function findFeat(cls, id) {
        for (var t = 0; t < cls.feats.length; t++) {
            for (var c = 0; c < cls.feats[t].length; c++) {
                if (cls.feats[t][c].id === id) {
                    return { feat: cls.feats[t][c], t: t, c: c, icon: cls.feats[t][c].icon };
                }
            }
        }
        return null;
    }

    function renderAll() {
        renderPicker();
        renderGrid();
        renderMoved();
        updateUrl();
    }

    /* ---------------------------------------------------------------- selection */
    function cellFeat(cell) {
        var t = +cell.dataset.tier, c = +cell.dataset.col;
        return { feat: state.cls.feats[t][c], tier: state.cls.tiers[t], t: t, c: c };
    }

    function toggle(cell) {
        var info = cellFeat(cell);
        if (rowLocked(info.tier)) {
            return false;
        }
        var picks = picksOf(state.cls);
        picks[info.t] = picks[info.t] === info.c + 1 ? 0 : info.c + 1;
        renderGrid();
        updateUrl();
        return true;
    }

    // after a re-render the old button is gone; find its replacement
    function sameCell(cell) {
        return els.grid.querySelector('.feat[data-tier="' + cell.dataset.tier + '"][data-col="' +
            cell.dataset.col + '"]');
    }

    /* ---------------------------------------------------------------- tooltip */
    function line(cls, text) {
        var d = document.createElement('div');
        d.className = cls;
        d.textContent = text;
        return d;
    }

    function fillTooltip(cell) {
        var info = cellFeat(cell);
        var f = info.feat, tp = f.tip;
        var picked = picksOf(state.cls)[info.t] === info.c + 1;
        var locked = rowLocked(info.tier);
        var tt = els.tooltip;
        tt.textContent = '';
        tt.appendChild(line('tt-name', f.name));
        if (tp.grants) {
            tt.appendChild(line('tt-sub', tp.grants));
        }
        if (f.passive) {
            tt.appendChild(line('tt-sub', 'Passive'));
        }
        tp.stats.forEach(function (s) {
            var d = document.createElement('div');
            d.className = 'tt-stat';
            var l = document.createElement('span'), r = document.createElement('span');
            l.textContent = s[0];
            r.textContent = s[1];
            d.appendChild(l);
            d.appendChild(r);
            tt.appendChild(d);
        });
        tp.desc.forEach(function (p) { tt.appendChild(line('tt-desc', p)); });
        tp.notes.forEach(function (n) {
            tt.appendChild(line(/^(Moved|Replaces)/.test(n) ? 'tt-note' : 'tt-note minor', n));
        });
        var action;
        if (locked) {
            action = line('tt-action unmet', 'Row locked at level ' + state.level + '.');
        } else if (picked) {
            action = line('tt-action chosen', 'Chosen. ' + (tip.mode === 'touch' ? 'Tap again' : 'Click') +
                ' to remove.');
        } else {
            action = line('tt-action', tip.mode === 'touch' ? 'Tap again (or long-press) to choose.' :
                'Click to choose this feat.');
        }
        tt.appendChild(action);
    }

    function showTooltip(cell, mode, x, y) {
        tip.cell = cell;
        tip.mode = mode;
        fillTooltip(cell);
        els.tooltip.hidden = false;
        document.querySelectorAll('.feat.hovered').forEach(function (e) { e.classList.remove('hovered'); });
        cell.classList.add('hovered');
        if (mode === 'mouse') {
            placeAtCursor(x, y);
        } else {
            placeAtCell(cell);
        }
    }

    function hideTooltip() {
        els.tooltip.hidden = true;
        if (tip.cell) {
            tip.cell.classList.remove('hovered');
        }
        tip.cell = null;
        tip.armed = null;
    }

    function clamp(v, lo, hi) { return Math.max(lo, Math.min(v, hi)); }

    function placeAtCursor(x, y) {
        var tt = els.tooltip, w = tt.offsetWidth, h = tt.offsetHeight;
        var vw = document.documentElement.clientWidth, vh = window.innerHeight;
        var left = x + 18, top = y + 18;
        if (left + w > vw - 8) { left = x - w - 14; }
        if (top + h > vh - 8) { top = y - h - 14; }
        tt.style.left = clamp(left, 8, Math.max(8, vw - w - 8)) + 'px';
        tt.style.top = clamp(top, 8, Math.max(8, vh - h - 8)) + 'px';
    }

    function placeAtCell(cell) {
        var tt = els.tooltip, r = cell.getBoundingClientRect(), w = tt.offsetWidth, h = tt.offsetHeight;
        var vw = document.documentElement.clientWidth, vh = window.innerHeight;
        var left = r.left, top = r.bottom + 6;
        if (top + h > vh - 8 && r.top - h - 6 >= 8) { top = r.top - h - 6; }
        tt.style.left = clamp(left, 8, Math.max(8, vw - w - 8)) + 'px';
        tt.style.top = clamp(top, 8, Math.max(8, vh - h - 8)) + 'px';
    }

    function refreshTooltip(cell) {
        var c = sameCell(cell);
        if (c) {
            var mode = tip.mode, armed = tip.armed;
            showTooltip(c, mode === 'mouse' ? 'touch' : mode);
            tip.mode = mode;
            tip.armed = armed ? c : null;
            fillTooltip(c);
            placeAtCell(c);
        }
        return c;
    }

    /* ---------------------------------------------------------------- input */
    var press = { timer: 0, fired: false, x: 0, y: 0, touch: false };

    function attachEvents(b) {
        b.addEventListener('pointerenter', function (e) {
            if (e.pointerType === 'mouse') {
                showTooltip(b, 'mouse', e.clientX, e.clientY);
            }
        });
        b.addEventListener('pointermove', function (e) {
            if (e.pointerType === 'mouse' && tip.cell === b) {
                placeAtCursor(e.clientX, e.clientY);
            } else if (press.timer && Math.hypot(e.clientX - press.x, e.clientY - press.y) > 10) {
                clearTimeout(press.timer);
                press.timer = 0;
            }
        });
        b.addEventListener('pointerleave', function (e) {
            if (e.pointerType === 'mouse' && tip.cell === b && document.activeElement !== b) {
                hideTooltip();
            }
        });
        b.addEventListener('pointerdown', function (e) {
            press.touch = e.pointerType !== 'mouse';
            press.fired = false;
            if (!press.touch) {
                return;
            }
            press.x = e.clientX;
            press.y = e.clientY;
            clearTimeout(press.timer);
            press.timer = setTimeout(function () {    // long-press: choose at once
                press.timer = 0;
                press.fired = true;
                tip.mode = 'touch';
                toggle(b);
                var c = sameCell(b);
                if (c) {
                    showTooltip(c, 'touch');
                    tip.armed = c;
                }
            }, LONG_PRESS_MS);
        });
        ['pointerup', 'pointercancel'].forEach(function (ev) {
            b.addEventListener(ev, function () {
                clearTimeout(press.timer);
                press.timer = 0;
            });
        });
        b.addEventListener('contextmenu', function (e) {
            if (press.touch) {
                e.preventDefault();
            }
        });
        b.addEventListener('click', function (e) {
            if (press.fired) {          // the long-press already chose it
                press.fired = false;
                return;
            }
            if (press.touch && e.detail !== 0) {
                press.touch = false;
                if (tip.armed !== b) {  // first tap: tooltip only
                    showTooltip(b, 'touch');
                    tip.armed = b;
                    return;
                }
                tip.mode = 'touch';
                toggle(b);
                refreshTooltip(b);
                return;
            }
            var wasMouse = tip.mode === 'mouse';
            var keyboard = e.detail === 0;
            toggle(b);
            var c = sameCell(b);
            if (c) {
                if (keyboard) {
                    c.focus();
                    showTooltip(c, 'focus');
                } else if (wasMouse) {
                    showTooltip(c, 'mouse', e.clientX, e.clientY);
                }
            }
        });
        b.addEventListener('focus', function () {
            if (b.matches(':focus-visible')) {
                showTooltip(b, 'focus');
            }
        });
        b.addEventListener('blur', function () {
            if (tip.cell === b && tip.mode === 'focus') {
                hideTooltip();
            }
        });
        b.addEventListener('keydown', function (e) {
            var keys = { ArrowLeft: [0, -1], ArrowRight: [0, 1], ArrowUp: [-1, 0], ArrowDown: [1, 0] };
            if (keys[e.key]) {
                var t = +b.dataset.tier + keys[e.key][0], c = +b.dataset.col + keys[e.key][1];
                var next = els.grid.querySelector('.feat[data-tier="' + t + '"][data-col="' + c + '"]');
                if (next) {
                    e.preventDefault();
                    next.focus();
                    showTooltip(next, 'focus');
                }
            }
        });
    }

    document.addEventListener('pointerdown', function (e) {
        if (!e.target.closest || !e.target.closest('.feat')) {
            hideTooltip();
        }
    });
    document.addEventListener('keydown', function (e) {
        if (e.key === 'Escape') {
            hideTooltip();
        }
    });
    window.addEventListener('scroll', function () {
        if (tip.cell && tip.mode !== 'mouse') {
            placeAtCell(tip.cell);
        } else if (tip.mode === 'mouse') {
            hideTooltip();
        }
    }, { passive: true });
    window.addEventListener('resize', function () {
        if (tip.cell) {
            placeAtCell(tip.cell);
        }
    });

    els.reset.addEventListener('click', function () {
        state.picks[state.cls.key] = state.cls.tiers.map(function () { return 0; });
        hideTooltip();
        renderGrid();
        updateUrl();
    });

    els.copy.addEventListener('click', function () {
        var url = shareUrl();
        var done = function () {
            els.copy.textContent = 'Copied!';
            els.copy.classList.add('done');
            setTimeout(function () {
                els.copy.textContent = 'Copy link';
                els.copy.classList.remove('done');
            }, 1500);
        };
        var fallback = function () {
            els.share.focus();
            els.share.select();
            try {
                if (document.execCommand('copy')) {
                    done();
                }
            } catch (e) { /* the URL stays selected for a manual copy */ }
        };
        if (navigator.clipboard && window.isSecureContext) {
            navigator.clipboard.writeText(url).then(done, fallback);
        } else {
            fallback();
        }
    });
    els.share.addEventListener('focus', function () { els.share.select(); });

    els.level.addEventListener('input', function () {
        state.level = +els.level.value;
        els.levelOut.textContent = state.level;
        hideTooltip();
        renderGrid();
    });

    window.addEventListener('hashchange', function () {
        if (readHash()) {
            hideTooltip();
            renderAll();
        }
    });

    /* ---------------------------------------------------------------- start */
    els.generated.textContent = DATA.generated;
    els.dataLevel.textContent = DATA.level;
    state.level = +els.level.value;
    els.levelOut.textContent = state.level;
    readHash();
    renderAll();
}());
