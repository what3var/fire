class Point { constructor(x, y) { this.x = x; this.y = y; } }
const T0 = process.hrtime.bigint();
const n = @N@;
let s = 0;
for (let i = 0; i < n; i++) { const p = new Point(i, i + 1); s = s + p.x + p.y; }
const us = Number((process.hrtime.bigint() - T0) / 1000n);
console.log(String(s)); console.log("kernel_us=" + us);
