/* tatum 词法自动机交互演示器（零依赖）。
 * 依赖 lexer-dfa.js（window.TATUM_LEXER_DFA：数据 + simulate + dump）。
 * 把 #lexer-sim 容器接上：状态图 SVG（按 JSON 坐标渲染）、输入框、
 * 步进/自动播放、记号流、诊断与状态转移面板。 */
(function () {
  'use strict';

  var DFA = window.TATUM_LEXER_DFA;
  if (!DFA) { return; }
  var data = DFA.data;

  var root = document.getElementById('lexer-sim');
  if (!root) { return; }

  var $ = function (id) { return document.getElementById(id); };
  var input = $('sim-input');
  var presetSel = $('sim-preset');
  var btnReset = $('sim-reset');
  var btnStep = $('sim-step');
  var btnRun = $('sim-run');
  var graphSvg = $('sim-graph');
  var stateName = $('sim-state-name');
  var depthEl = $('sim-depth');
  var tokenList = $('sim-tokens');
  var errorPanel = $('sim-error-panel');
  var errorEl = $('sim-error');
  var transList = $('sim-trans');

  /* 精选示例（覆盖各分派分支与错误路径） */
  var PRESETS = [
    ['#const x = 0x1F', '#const x = 0x1F'],
    ['f(1,\n  2);  —— 括号内换行不结束语句', 'f(1,\n  2);'],
    ['db 1to16, 0x1F, 1.5e3  —— 广播数字与浮点', 'db 1to16, 0x1F, 1.5e3'],
    ['str "a\\"b" \'x\'  —— 转义字符串', 'str "a\\"b" \'x\''],
    ['a /* multi\nline */ b  —— 跨行块注释', 'a /* multi\nline */ b'],
    ['arr[0..8] tail...  —— .. 与 ...', 'arr[0..8] tail...'],
    ['(]\n  —— 共享深度计数器', '(]\n'],
    ['0x1G  —— 非法数字字面量', '0x1G'],
    ['/*/  —— 未闭合块注释', '/*/'],
    ['"ab\\  —— 未闭合字符串', '"ab\\']
  ];

  var states = {};
  data.states.forEach(function (s) { states[s.id] = s; });
  var byFrom = {};
  var byPair = {};
  data.transitions.forEach(function (t) {
    (byFrom[t.from] = byFrom[t.from] || []).push(t);
    var k = t.from + '->' + t.to;
    (byPair[k] = byPair[k] || []).push(t);
  });

  /* ---------- 状态图渲染（与生成器 SVG 同布局，交互增强） ---------- */

  var GROUP_COLORS = {
    main: '#e8ede9', comment: '#e2ece4', string: '#f0e7dc',
    number: '#e2e9f0', op: '#f0ecd9', error: '#f0e0dd'
  };
  var PAD = 70;
  var minX = Infinity, minY = Infinity, maxX = -Infinity, maxY = -Infinity;
  data.states.forEach(function (s) {
    minX = Math.min(minX, s.x); maxX = Math.max(maxX, s.x);
    minY = Math.min(minY, s.y); maxY = Math.max(maxY, s.y);
  });

  function actionText(t) {
    var parts = [];
    if (t.next) { parts.push('前瞻:' + t.next.join('+')); }
    if (t.depth === '0') { parts.push('d==0'); }
    if (t.depth === '>0') { parts.push('d>0'); }
    var a = t.action || {};
    if (a.emit) { parts.push('发:' + a.emit); }
    if (a.counter === '+1') { parts.push('d+1'); }
    if (a.counter === '-1') { parts.push('d-1'); }
    if (a.error) { parts.push('错:' + a.error); }
    if (t.peek) { parts.push('不消费'); }
    return parts.length ? parts.join(' ') : '—';
  }

  function esc(s) {
    return String(s).replace(/&/g, '&amp;').replace(/</g, '&lt;')
      .replace(/>/g, '&gt;').replace(/"/g, '&quot;');
  }

  /* LABEL_SPANS_HELPER_START */
  function edgeLabelSpans(ts, x) {
    return ts.map(function (t, i) {
      return '<tspan x="' + x + '" dy="' + (i === 0 ? '0' : '11') + '">' +
        esc(t.on + ' | ' + actionText(t)) + '</tspan>';
    }).join('');
  }
  /* LABEL_SPANS_HELPER_END */

  function renderGraph() {
    var W = maxX - minX + PAD * 2, H = maxY - minY + PAD * 2;
    var gx = function (x) { return x - minX + PAD; };
    var gy = function (y) { return y - minY + PAD; };
    var svg = [];
    svg.push('<svg viewBox="0 0 ' + W + ' ' + H + '">');
    svg.push('<defs><marker id="sim-arw" viewBox="0 0 10 10" refX="9" ' +
      'refY="5" markerWidth="6" markerHeight="6" ' +
      'orient="auto-start-reverse"><path d="M0,0L10,5L0,10z" fill="#7a8275"/></marker>' +
      '<marker id="sim-arw-red" viewBox="0 0 10 10" refX="9" refY="5" ' +
      'markerWidth="6" markerHeight="6" ' +
      'orient="auto-start-reverse"><path d="M0,0L10,5L0,10z" fill="#a3432f"/></marker></defs>');
    Object.keys(byPair).forEach(function (k) {
      var parts = k.split('->');
      var a = states[parts[0]], b = states[parts[1]];
      var ts = byPair[k];
      var isErr = parts[1] === 'ERR';
      var cls = 'sim-edge' + (isErr ? ' sim-edge-err' : '') +
        ' sim-edge-' + esc(parts[0]) + '-' + esc(parts[1]);
      if (parts[0] === parts[1]) {
        var cx = gx(a.x), cy = gy(a.y) - 30;
        svg.push('<path class="' + cls + '" d="M' + (cx + 16) + ',' + cy +
          ' a16,16 0 1,1 -32,0" fill="none" stroke-width="1.2" ' +
          'marker-end="url(' + (isErr ? '#sim-arw-red' : '#sim-arw') + ')"/>');
        svg.push('<text class="sim-edge-label" x="' + cx + '" y="' + (cy - 12) +
          '" text-anchor="middle" font-size="8">' +
          edgeLabelSpans(ts, cx) + '</text>');
        return;
      }
      var x1 = gx(a.x), y1 = gy(a.y), x2 = gx(b.x), y2 = gy(b.y);
      svg.push('<line class="' + cls + '" x1="' + x1 + '" y1="' + y1 +
        '" x2="' + x2 + '" y2="' + y2 + '" stroke-width="1.2" ' +
        'marker-end="url(' + (isErr ? '#sim-arw-red' : '#sim-arw') + ')"/>');
      var mx = (x1 + x2) / 2, my = (y1 + y2) / 2 - 4;
      svg.push('<text class="sim-edge-label" x="' + mx + '" y="' + my +
        '" text-anchor="middle" font-size="8">' +
        edgeLabelSpans(ts, mx) + '</text>');
    });
    data.states.forEach(function (s) {
      var x = gx(s.x), y = gy(s.y), w = 108, h = 40;
      svg.push('<g class="sim-node" id="sim-node-' + esc(s.id) +
        '" data-state="' + esc(s.id) + '">');
      svg.push('<rect x="' + (x - w / 2) + '" y="' + (y - h / 2) +
        '" width="' + w + '" height="' + h + '" rx="10" fill="' +
        GROUP_COLORS[s.group] + '" stroke="#7a8275" stroke-width="1.4"/>');
      svg.push('<text x="' + x + '" y="' + (y - 5) +
        '" text-anchor="middle" font-size="12" font-weight="bold" ' +
        'fill="#1c1f1b">' + esc(s.id) + '</text>');
      svg.push('<text x="' + x + '" y="' + (y + 11) +
        '" text-anchor="middle" font-size="9" fill="#5d6158">' +
        esc(s.name) + '</text>');
      svg.push('</g>');
    });
    svg.push('</svg>');
    graphSvg.innerHTML = svg.join('');
    graphSvg.style.width = '100%';
    graphSvg.style.height = 'auto';
    graphSvg.style.maxHeight = '560px';
  }

  /* ---------- 模拟与步进 ---------- */

  var result = null;   /* simulate 结果 */
  var stepIdx = -1;    /* -1：尚未开始 */
  var timer = null;

  function resetSim() {
    stopTimer();
    result = DFA.simulate(input.value, { trace: true });
    stepIdx = -1;
    renderTokens(-1);
    highlightState(null, null);
    renderTrans(null);
    errorPanel.hidden = true;
    stateName.textContent = 'START';
    depthEl.textContent = 'd=0';
    btnStep.disabled = false;
    btnRun.textContent = '自动播放';
  }

  function renderTokens(upto) {
    var toks = upto < 0 ? [] : result.tokens.slice(0, upto);
    tokenList.innerHTML = '';
    toks.forEach(function (t) {
      var li = document.createElement('li');
      var k = document.createElement('span');
      k.className = 'sim-kind';
      k.textContent = t.kind;
      li.appendChild(k);
      li.appendChild(document.createTextNode(
        ' ' + t.line + ':' + t.col + ' ' + JSON.stringify(t.text)));
      tokenList.appendChild(li);
    });
  }

  function highlightState(stateId, trans) {
    document.querySelectorAll('.sim-node rect').forEach(function (r) {
      r.setAttribute('stroke', '#7a8275');
      r.setAttribute('stroke-width', '1.4');
    });
    document.querySelectorAll('.sim-edge').forEach(function (e) {
      e.classList.remove('sim-edge-hot');
    });
    if (stateId) {
      var g = document.getElementById('sim-node-' + stateId);
      if (g) {
        g.querySelector('rect').setAttribute('stroke', '#9a6b1f');
        g.querySelector('rect').setAttribute('stroke-width', '3');
      }
    }
    if (trans) {
      document.querySelectorAll('.sim-edge-' + trans.from + '-' + trans.to)
        .forEach(function (e) { e.classList.add('sim-edge-hot'); });
    }
  }

  function renderTrans(stateId) {
    if (!stateId) {
      transList.innerHTML = '';
      var li = document.createElement('li');
      li.className = 'sim-trans-hint';
      li.textContent = '点击图中任一状态查看其全部转移（按分派优先级排序）。';
      transList.appendChild(li);
      return;
    }
    transList.innerHTML = '';
    (byFrom[stateId] || []).forEach(function (t) {
      var li = document.createElement('li');
      li.textContent = t.on + (t.next ? '(' + t.next.join('+') + ')' : '') +
        ' → ' + t.to + '  ' + actionText(t);
      transList.appendChild(li);
    });
  }

  function step() {
    if (!result) { resetSim(); }
    if (stepIdx + 1 < result.steps.length) {
      stepIdx++;
      var st = result.steps[stepIdx];
      stateName.textContent = st.state + (st.state === 'ERR' ? '（诊断）' : '');
      depthEl.textContent = 'd=' + st.depth +
        '  位置 ' + st.line + ':' + st.col;
      highlightState(st.state, st.trans);
      renderTokens(st.ntok);
      if (st.trans.action && st.trans.action.error) {
        var e = result.error;
        errorPanel.hidden = false;
        errorEl.textContent = e.line + ':' + e.col + ' ' + e.msg +
          '（扫描终止，已扫记号保留）';
        btnStep.disabled = true;
        stopTimer();
      }
      return true;
    }
    /* 步进结束：展示最终状态 */
    stopTimer();
    stateName.textContent = 'START';
    depthEl.textContent = 'd=0';
    highlightState(null, null);
    if (result.error) {
      errorPanel.hidden = false;
      errorEl.textContent = result.error.line + ':' + result.error.col +
        ' ' + result.error.msg + '（扫描终止，已扫记号保留）';
      btnStep.disabled = true;
    } else {
      renderTokens(result.tokens.length);
      btnStep.disabled = true;
    }
    return false;
  }

  function stopTimer() {
    if (timer) { clearInterval(timer); timer = null; }
  }

  /* ---------- 事件接线 ---------- */

  PRESETS.forEach(function (p) {
    var o = document.createElement('option');
    o.textContent = p[0];
    o.value = p[1];
    presetSel.appendChild(o);
  });
  presetSel.addEventListener('change', function () {
    if (presetSel.value) { input.value = presetSel.value; }
    resetSim();
  });
  input.addEventListener('input', resetSim);
  btnReset.addEventListener('click', resetSim);
  btnStep.addEventListener('click', step);
  btnRun.addEventListener('click', function () {
    if (timer) { stopTimer(); btnRun.textContent = '自动播放'; return; }
    if (result && (stepIdx >= result.steps.length - 1 ||
                   (result.error && btnStep.disabled))) { resetSim(); }
    btnRun.textContent = '暂停';
    timer = setInterval(function () {
      if (!step()) { stopTimer(); btnRun.textContent = '自动播放'; }
    }, 350);
  });
  graphSvg.addEventListener('click', function (ev) {
    var g = ev.target.closest('.sim-node');
    if (g) { renderTrans(g.getAttribute('data-state')); }
  });

  renderGraph();
  resetSim();
})();
