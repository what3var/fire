const T0 = process.hrtime.bigint();
const n = @N@;
let s = 0;
for (let i = 0; i < n; i++) { s += i % 7; }
const us = Number((process.hrtime.bigint() - T0) / 1000n);
console.log(String(s)); console.log("kernel_us=" + us);
