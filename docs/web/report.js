(function () {
  'use strict';

  var DATA = window.REPORT_DATA || [];
  var META = window.REPORT_META || {};
  var TYPES = ['单元', '宏', 'Golden 正常', 'Golden 错误'];
  var SLUG = { '单元': 'unit', '宏': 'macro', 'Golden 正常': 'golden', 'Golden 错误': 'fail' };

  var total = DATA.length;
  var passed = 0;
  var totalMs = 0;
  var typeCount = { '单元': 0, '宏': 0, 'Golden 正常': 0, 'Golden 错误': 0 };

  DATA.forEach(function (d) {
    if (d.status === 'pass') passed++;
    totalMs += d.ms || 0;
    if (typeCount[d.type] != null) typeCount[d.type]++;
  });
  var failed = total - passed;

  function fmt(ms) {
    if (ms >= 1000) return (ms / 1000).toFixed(3) + ' s';
    return ms + ' ms';
  }

  // meta + badge
  var badgeEl = document.getElementById('badge');
  if (badgeEl) {
    badgeEl.textContent = failed ? '有失败' : '全部通过';
    if (failed) badgeEl.classList.add('bad');
  }
  var metaEl = document.getElementById('meta');
  if (metaEl) metaEl.textContent = (META.meta || '') + (META.badge ? ' · ' + META.badge : '');

  // 概要卡片
  document.getElementById('summary').innerHTML = [
    ['测试总数', total, '', 'all'],
    ['通过', passed, 'ok', 'pass'],
    ['失败', failed, failed ? 'bad' : '', 'fail'],
    ['总耗时', fmt(totalMs), '', 'time']
  ].map(function (c) {
    return '<button type="button" class="stat-card" data-action="' + c[3] + '">' +
      '<span class="stat-label">' + c[0] + '</span>' +
      '<span class="stat-value' + (c[2] ? ' ' + c[2] : '') + '">' + c[1] + '</span></button>';
  }).join('');

  // 类型分布条 + 图例
  function pct(t) { return total ? (typeCount[t] / total * 100) : 0; }

  document.getElementById('typebar').innerHTML = TYPES.map(function (t) {
    return '<span class="seg seg-' + SLUG[t] + '" style="width:' + pct(t) + '%" title="' + t + '：' + typeCount[t] + ' 个（' + pct(t).toFixed(1) + '%）"></span>';
  }).join('');

  document.getElementById('legend').innerHTML = TYPES.map(function (t) {
    return '<span class="legend-item" data-type="' + t + '"><i class="dot dot-' + SLUG[t] + '"></i>' + t + ' <b>' + typeCount[t] + '</b>（' + pct(t).toFixed(1) + '%）</span>';
  }).join('');

  // 通过率
  var ratePct = total ? (passed / total * 100) : 0;
  document.getElementById('rate-value').textContent = ratePct.toFixed(1) + '%';
  document.getElementById('rate-fill').style.width = ratePct + '%';
  document.getElementById('rate-label').textContent = '通过 ' + passed + ' / ' + total;

  // 类型标签
  var tabsEl = document.getElementById('tabs');
  function renderTabs() {
    var tabs = [['', '全部', total]].concat(TYPES.map(function (t) { return [t, t, typeCount[t]]; }));
    tabsEl.innerHTML = tabs.map(function (t) {
      return '<button type="button" class="tab' + (currentType === t[0] ? ' active' : '') + '" data-type="' + t[0] + '">' + t[1] + ' <b>' + t[2] + '</b></button>';
    }).join('');
  }

  // 状态
  var currentType = '';
  var currentStatus = 'all';
  var query = '';

  function filtered() {
    return DATA.filter(function (d) {
      if (currentType && d.type !== currentType) return false;
      if (currentStatus === 'pass' && d.status !== 'pass') return false;
      if (currentStatus === 'fail' && d.status === 'pass') return false;
      if (query && d.name.toLowerCase().indexOf(query) === -1) return false;
      return true;
    });
  }

  function renderRows() {
    var list = filtered();
    var tbody = document.getElementById('rows');
    if (!list.length) {
      tbody.innerHTML = '<tr><td colspan="4"><div class="empty">没有匹配的用例</div></td></tr>';
    } else {
      tbody.innerHTML = list.map(function (d) {
        var pass = d.status === 'pass';
        var slug = SLUG[d.type] || 'unit';
        return '<tr>' +
          '<td>' + (pass ? '<span class="status-pill pass">通过</span>' : '<span class="status-pill fail">失败</span>') + '</td>' +
          '<td><span class="type-tag type-' + slug + '">' + d.type + '</span></td>' +
          '<td class="name">' + d.name + '</td>' +
          '<td class="num">' + fmt(d.ms) + '</td>' +
          '</tr>';
      }).join('');
    }
    document.getElementById('count-line').textContent = '显示 ' + list.length + ' / ' + total + ' 个用例';
  }

  // 事件（委托）
  document.addEventListener('click', function (e) {
    var card = e.target.closest('.stat-card');
    if (card) {
      currentStatus = (card.dataset.action === 'all' || card.dataset.action === 'time') ? 'all' : card.dataset.action;
      renderRows();
      return;
    }
    var tab = e.target.closest('.tab');
    if (tab) {
      currentType = tab.dataset.type;
      renderTabs();
      renderRows();
      return;
    }
    var legend = e.target.closest('.legend-item');
    if (legend) {
      currentType = legend.dataset.type;
      renderTabs();
      renderRows();
    }
  });

  var search = document.getElementById('search');
  if (search) {
    search.addEventListener('input', function () {
      query = search.value.trim().toLowerCase();
      renderRows();
    });
  }

  // 初始化
  renderTabs();
  renderRows();
})();
