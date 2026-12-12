const T0 = process.hrtime.bigint();
const n = @N@;
let x = 0.0;
for (let i = 0; i < n; i++) { x = x + i * 0.5 - x / 3.0; }
const r = Math.trunc(x * 1000.0);
const us = Number((process.hrtime.bigint() - T0) / 1000n);
console.log(String(r)); console.log("kernel_us=" + us);
