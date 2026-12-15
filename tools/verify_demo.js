/* 无浏览器环境下的轻量验证：用 DOM 桩跑 demo.html 的内联脚本，
 * 检查渲染出的表格数字是否与 C 程序导出的数据一致。 */
const fs = require('fs');
const path = require('path');
const vm = require('vm');

const root = path.dirname(__dirname);   // 本脚本在 tools/ 下
const html = fs.readFileSync(path.join(root, 'demo.html'), 'utf8');
const inline = html.match(/<script>([\s\S]*?)<\/script>/g).pop()
                   .replace(/^<script>/, '').replace(/<\/script>$/, '');

const dataSrc = fs.readFileSync(path.join(root, 'out', 'traces_data.js'), 'utf8');

function El(id) {
  return {
    id, innerHTML: '', textContent: '', value: '', disabled: false,
    children: [],
    appendChild(c) { this.children.push(c); },
    querySelector() { return null; },
    scrollIntoView() {},
    onclick: null,
  };
}

const store = {};
/* 浏览器里 <option selected> 会给出默认值，桩里要显式补上 */
const initialValue = { nf: '3', algo: 'FIFO' };
const document = {
  getElementById(id) {
    if (!store[id]) { store[id] = El(id); if (initialValue[id]) store[id].value = initialValue[id]; }
    return store[id];
  },
  createElement() { return El('option'); },
  addEventListener() {},
  body: { insertAdjacentHTML() {} },
};

const window = {};
const sandbox = { window, document, console, setInterval, clearInterval, Math, parseInt, String, Number, Array, Object, JSON };
sandbox.globalThis = sandbox;
vm.createContext(sandbox);
vm.runInContext(dataSrc, sandbox);
try {
  vm.runInContext(inline, sandbox);
} catch (e) {
  console.log('FAIL: 内联脚本执行报错 :: ' + e.message);
  process.exit(1);
}

const problems = [];
function check(name, cond, extra) {
  if (!cond) problems.push(name + (extra ? ' :: ' + extra : ''));
}

// 页面元素 id 是否都被脚本取到
['seq','nf','algo','reset','prev','play','next','end','seqline','frames','state','trace','cmp','cmpNote','summary']
  .forEach(id => check('missing element ' + id, !!store[id]));

// 初始渲染：应停在序列 0、3 框、FIFO
check('序列下拉未填', store.seq.children.length === 5);
check('序列下拉值未选中', store.seq.value === 'S1_cycle', String(store.seq.value));

// 点四次下一步 -> S1 3框 FIFO 前 4 步
store.next.onclick(); store.next.onclick(); store.next.onclick(); store.next.onclick();
check('第4步状态行未更新', /第 <b>4<\/b> 次访问页 <b>4<\/b>/.test(store.state.innerHTML), store.state.innerHTML);
check('第4步应显示淘汰页 1', /淘汰页 1/.test(store.state.innerHTML), store.state.innerHTML);
check('轨迹表应有 24 行数据', (store.trace.innerHTML.match(/<tr/g) || []).length === 25,
      'rows=' + (store.trace.innerHTML.match(/<tr/g) || []).length);
check('比较表应有三行', (store.cmp.innerHTML.match(/<tr/g) || []).length === 4);

// 切到 S5 + 4 框：FIFO 缺页 10
store.seq.value = 'S5_belady';
store.nf.value = '4';
store.algo.value = 'FIFO';
store.nf.onchange();
check('S5 4框 FIFO 未加载', store.trace.innerHTML.length > 0);
store.end.onclick();
check('S5 4框 累计缺页应为 10', /累计缺页 10 次/.test(store.state.innerHTML), store.state.innerHTML);

// Clock 模式：引用位与指针列
store.algo.value = 'Clock';
store.algo.onchange();
store.end.onclick();
check('Clock 未显示引用位', /引用位/.test(store.trace.innerHTML));
check('Clock 未显示指针', /指针/.test(store.frames.innerHTML) || /指针/.test(store.state.innerHTML));

if (problems.length) {
  console.log('FAIL');
  problems.forEach(p => console.log(' - ' + p));
  process.exit(1);
}
console.log('demo.html 渲染逻辑验证通过：元素齐全、步进/切换/比较表输出与数据一致');