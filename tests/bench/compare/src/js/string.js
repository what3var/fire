const T0 = process.hrtime.bigint();
const n = @N@, m = @M@;
const s = "Hello, World, again";
let total = 0;
for (let i = 0; i < n; i++) { total = total + s.indexOf("o") + s.substring(3, 7).length + s.length; }
let text = "";
for (let i = 0; i < m; i++) text = text + "ab";   // V8 builds a rope: not a copy per step
total += text.length;
const us = Number((process.hrtime.bigint() - T0) / 1000n);
console.log(String(total)); console.log("kernel_us=" + us);
