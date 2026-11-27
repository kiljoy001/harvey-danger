export default function power(base, exp) {
  var r = 1;
  for (var i = 0; i < exp; i++) r *= base;
  return r;
}
