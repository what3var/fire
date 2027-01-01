const T0 = process.hrtime.bigint();
const n = @N@;
const add = (a, b) => a + b;
let acc = 0;
for (let i = 0; i < n; i++) acc = add(acc, i);
const us = Number((process.hrtime.bigint() - T0) / 1000n);
console.log(String(acc)); console.log("kernel_us=" + us);
