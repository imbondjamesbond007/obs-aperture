// Aperture iris mark: six blades between an outer circle and an inner hexagon.
// irisSVG(size, open) -> SVG string. open = inner hexagon radius / outer radius.
function irisSVG(size, open = 0.42, id = 'ir') {
  const R = 50, n = 6, rot = -Math.PI / 2 + 0.18;
  const P = (a, r = R) => [r * Math.cos(a), r * Math.sin(a)];
  // Each blade edge is a line tangent to the inner circle of radius r0.
  const r0 = R * open;
  const lines = [];
  for (let i = 0; i < n; i++) {
    const a = rot + i * 2 * Math.PI / n;            // tangent point angle on inner circle
    const t = P(a, r0), d = [-Math.sin(a), Math.cos(a)];  // tangent direction
    lines.push({ t, d });
  }
  const meet = (L1, L2) => {          // intersection of two lines
    const [x1, y1] = L1.t, [dx1, dy1] = L1.d, [x2, y2] = L2.t, [dx2, dy2] = L2.d;
    const den = dx1 * dy2 - dy1 * dx2;
    const s = ((x2 - x1) * dy2 - (y2 - y1) * dx2) / den;
    return [x1 + s * dx1, y1 + s * dy1];
  };
  const hitCircle = (L) => {          // where the line leaves the outer circle, forward direction
    const [x, y] = L.t, [dx, dy] = L.d;
    const b = x * dx + y * dy, c = x * x + y * y - R * R;
    const s = -b + Math.sqrt(b * b - c);
    return [x + s * dx, y + s * dy];
  };
  let blades = '';
  for (let i = 0; i < n; i++) {
    const L = lines[i], Ln = lines[(i + 1) % n];
    const v = meet(L, Ln);                  // inner hexagon corner
    const e = hitCircle(L);                 // blade edge reaches the rim
    const vp = meet(lines[(i + n - 1) % n], L); // previous corner
    const eAng = Math.atan2(e[1], e[0]);
    const e2 = hitCircle(Ln);
    const e2Ang = Math.atan2(e2[1], e2[0]);
    // blade: previous corner -> along line i to rim -> arc along rim -> back along line i+1 to corner v
    const shade = 0.55 + 0.45 * ((i % 3) / 2);
    blades += `<path d="M${vp[0].toFixed(2)},${vp[1].toFixed(2)} L${e[0].toFixed(2)},${e[1].toFixed(2)} A${R},${R} 0 0 1 ${e2[0].toFixed(2)},${e2[1].toFixed(2)} L${v[0].toFixed(2)},${v[1].toFixed(2)} Z" fill="url(#${id}g)" fill-opacity="${shade.toFixed(2)}" stroke="#0a0a0c" stroke-width="1.6" stroke-linejoin="round"/>`;
  }
  return `<svg xmlns="http://www.w3.org/2000/svg" width="${size}" height="${size}" viewBox="-54 -54 108 108">
  <defs><linearGradient id="${id}g" x1="0" y1="-1" x2="0.4" y2="1"><stop offset="0" stop-color="#FFD27A"/><stop offset="0.55" stop-color="#FF8A3D"/><stop offset="1" stop-color="#E2452F"/></linearGradient></defs>
  <circle r="${R + 2}" fill="#0a0a0c"/>${blades}<circle r="${R + 1.2}" fill="none" stroke="#FFB65C" stroke-opacity="0.9" stroke-width="2.4"/></svg>`;
}
