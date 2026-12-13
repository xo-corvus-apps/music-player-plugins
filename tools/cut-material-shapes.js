#!/usr/bin/env node
// Cuts shapes out of Material 3 Expressive's shape library, MaterialShapes,
// into flat SVG outlines for the Material skin's icons/ folder. The skin's
// SVG reader takes no curves it can't flatten and no transforms, and at most
// 256 segments in a shape, so each shape is made here as a polygon of
// points before it ships.
//
//   node tools/cut-material-shapes.js OUTDIR [name ...]
//
// It is a port of androidx.graphics.shapes (RoundedPolygon, its RoundedCorner
// and Cubic.circularArc, `star` and `rectangle`) and of the lines of
// androidx.compose.material3.MaterialShapes that make each shape, from the
// sources at github.com/androidx/androidx, Apache License 2.0, Copyright 2024
// The Android Open Source Project. The numbers are the library's own; nothing
// here is drawn by hand. The shapes are normalized as the library does it, to
// a unit square, and written at 100 by 100.
//
// The shapes made, by their MaterialShapes names: square (Square), cookie9
// (Cookie9Sided), cookie12 (Cookie12Sided) and sunny (Sunny). Which key wears
// which is the skin's, not this tool's. Not MaterialShapes' are the squircle,
// the squircle (a superellipse), squircle-soft, circle and rounded-square,
// and cover, the cover's own, a squircle for now. With no names it makes the
// ones the skin ships: square, cookie9 and cover.

"use strict";

const fs = require("fs");
const path = require("path");

const DISTANCE_EPSILON = 1e-4;
const SIZE = 100;
// At most this many points in a shape: the reader's 256 segments, with room.
const MAX_POINTS = 240;

function sub(a, b) { return { x: a.x - b.x, y: a.y - b.y }; }
function add(a, b) { return { x: a.x + b.x, y: a.y + b.y }; }
function mul(a, k) { return { x: a.x * k, y: a.y * k }; }
function dist(a) { return Math.hypot(a.x, a.y); }
function dot(a, b) { return a.x * b.x + a.y * b.y; }
function dir(a) { const d = dist(a); return { x: a.x / d, y: a.y / d }; }
function rot90(a) { return { x: -a.y, y: a.x }; }
function lerp(a, b, f) { return add(mul(a, 1 - f), mul(b, f)); }

// A cubic as its four points.
function cubic(p0, p1, p2, p3) { return [p0, p1, p2, p3]; }
function straight(a, b) {
  return cubic(a, lerp(a, b, 1 / 3), lerp(a, b, 2 / 3), b);
}

function circularArc(center, p0, p1) {
  const p0d = dir(sub(p0, center));
  const p1d = dir(sub(p1, center));
  const r0 = rot90(p0d);
  const r1 = rot90(p1d);
  const clockwise = dot(r0, sub(p1, center)) >= 0;
  const cosa = dot(p0d, p1d);
  if (cosa > 0.999) {
    return straight(p0, p1);
  }
  const k = dist(sub(p0, center)) * 4 / 3 *
    (Math.sqrt(2 * (1 - cosa)) - Math.sqrt(1 - cosa * cosa)) / (1 - cosa) *
    (clockwise ? 1 : -1);
  return cubic(p0, add(p0, mul(r0, k)), sub(p1, mul(r1, k)), p1);
}

function reverse(c) { return [c[3], c[2], c[1], c[0]]; }

function lineIntersection(p0, d0, p1, d1) {
  const rd1 = rot90(d1);
  const den = dot(d0, rd1);
  if (Math.abs(den) < DISTANCE_EPSILON) return null;
  const num = dot(sub(p1, p0), rd1);
  if (Math.abs(den) < DISTANCE_EPSILON * Math.abs(num)) return null;
  return add(p0, mul(d0, num / den));
}

// RoundedCorner: the rounding at p1, between p0 and p2.
function roundedCorner(p0, p1, p2, rounding) {
  const c = { p0, p1, p2, center: { x: 0, y: 0 } };
  const v01 = sub(p0, p1);
  const v21 = sub(p2, p1);
  const d01 = dist(v01);
  const d21 = dist(v21);

  c.radius = 0;
  c.smoothing = 0;
  c.expectedRoundCut = 0;
  if (d01 > 0 && d21 > 0) {
    c.d1 = mul(v01, 1 / d01);
    c.d2 = mul(v21, 1 / d21);
    c.radius = rounding.radius;
    c.smoothing = rounding.smoothing;
    const cos = dot(c.d1, c.d2);
    const sin = Math.sqrt(1 - cos * cos);
    c.expectedRoundCut = sin > 1e-3 ? c.radius * (cos + 1) / sin : 0;
  }
  c.expectedCut = (1 + c.smoothing) * c.expectedRoundCut;

  function actualSmoothing(allowedCut) {
    if (allowedCut > c.expectedCut) return c.smoothing;
    if (allowedCut > c.expectedRoundCut) {
      return c.smoothing * (allowedCut - c.expectedRoundCut) /
        (c.expectedCut - c.expectedRoundCut);
    }
    return 0;
  }

  function flanking(actualRoundCut, smooth, corner, sideStart, inter,
                    otherInter, center, actualR) {
    const sideDirection = dir(sub(sideStart, corner));
    const curveStart = add(corner,
      mul(sideDirection, actualRoundCut * (1 + smooth)));
    const p = lerp(inter, mul(add(inter, otherInter), 0.5), smooth);
    const curveEnd = add(center, mul(dir(sub(p, center)), actualR));
    const tangent = rot90(sub(curveEnd, center));
    const anchorEnd = lineIntersection(sideStart, sideDirection, curveEnd,
      tangent) || inter;
    const anchorStart = mul(add(curveStart, mul(anchorEnd, 2)), 1 / 3);
    return cubic(curveStart, anchorStart, anchorEnd, curveEnd);
  }

  c.getCubics = function (allowedCut0, allowedCut1) {
    const allowedCut = Math.min(allowedCut0, allowedCut1);
    if (c.expectedRoundCut < DISTANCE_EPSILON || allowedCut < DISTANCE_EPSILON ||
        c.radius < DISTANCE_EPSILON) {
      c.center = p1;
      return [straight(p1, p1)];
    }
    const actualRoundCut = Math.min(allowedCut, c.expectedRoundCut);
    const s0 = actualSmoothing(allowedCut0);
    const s1 = actualSmoothing(allowedCut1);
    const actualR = c.radius * actualRoundCut / c.expectedRoundCut;
    const centerDistance = Math.sqrt(actualR * actualR +
      actualRoundCut * actualRoundCut);
    c.center = add(p1, mul(dir(mul(add(c.d1, c.d2), 0.5)), centerDistance));
    const i0 = add(p1, mul(c.d1, actualRoundCut));
    const i2 = add(p1, mul(c.d2, actualRoundCut));
    const f0 = flanking(actualRoundCut, s0, p1, p0, i0, i2, c.center, actualR);
    const f2 = reverse(flanking(actualRoundCut, s1, p1, p2, i2, i0, c.center,
      actualR));
    return [f0, circularArc(c.center, f0[3], f2[0]), f2];
  };
  return c;
}

// RoundedPolygon(vertices, rounding, perVertexRounding): the cubics all the
// way round, corners and the edges between them.
function roundedPolygon(vertices, rounding, perVertex) {
  const n = vertices.length;
  const corners = [];
  const cs = [];
  let i;

  for (i = 0; i < n; ++i) {
    cs.push(roundedCorner(vertices[(i + n - 1) % n], vertices[i],
      vertices[(i + 1) % n], perVertex ? perVertex[i] : rounding));
  }
  const adjusts = [];
  for (i = 0; i < n; ++i) {
    const expectedRound = cs[i].expectedRoundCut + cs[(i + 1) % n].expectedRoundCut;
    const expected = cs[i].expectedCut + cs[(i + 1) % n].expectedCut;
    const side = dist(sub(vertices[i], vertices[(i + 1) % n]));
    if (expectedRound > side) {
      adjusts.push([side / expectedRound, 0]);
    } else if (expected > side) {
      adjusts.push([1, (side - expectedRound) / (expected - expectedRound)]);
    } else {
      adjusts.push([1, 1]);
    }
  }
  for (i = 0; i < n; ++i) {
    const cuts = [];
    let d;

    for (d = 0; d <= 1; ++d) {
      const a = adjusts[(i + n - 1 + d) % n];

      cuts.push(cs[i].expectedRoundCut * a[0] +
        (cs[i].expectedCut - cs[i].expectedRoundCut) * a[1]);
    }
    corners.push(cs[i].getCubics(cuts[0], cuts[1]));
  }
  const out = [];
  for (i = 0; i < n; ++i) {
    const last = corners[i][corners[i].length - 1];
    const next = corners[(i + 1) % n][0];

    out.push({ corner: true, cubics: corners[i] });
    out.push({ corner: false, cubics: [straight(last[3], next[0])] });
  }
  return out;
}

function star(num, radius, innerRadius, rounding) {
  const v = [];
  let i;

  for (i = 0; i < num; ++i) {
    const a = Math.PI / num * 2 * i;
    const b = Math.PI / num * (2 * i + 1);

    v.push({ x: Math.cos(a) * radius, y: Math.sin(a) * radius });
    v.push({ x: Math.cos(b) * innerRadius, y: Math.sin(b) * innerRadius });
  }
  return roundedPolygon(v, rounding, null);
}

function rectangle(width, height, rounding) {
  const l = -width / 2;
  const t = -height / 2;
  const r = width / 2;
  const b = height / 2;

  return roundedPolygon([{ x: r, y: b }, { x: l, y: b }, { x: l, y: t },
    { x: r, y: t }], rounding, null);
}

function transformed(poly, f) {
  return poly.map((feat) => ({
    corner: feat.corner,
    cubics: feat.cubics.map((c) => c.map(f)),
  }));
}

function at(c, t) {
  const u = 1 - t;

  return {
    x: u * u * u * c[0].x + 3 * u * u * t * c[1].x + 3 * u * t * t * c[2].x +
      t * t * t * c[3].x,
    y: u * u * u * c[0].y + 3 * u * u * t * c[1].y + 3 * u * t * t * c[2].y +
      t * t * t * c[3].y,
  };
}

// The library's normalized(): the bounds taken to a unit square, centred.
function normalized(poly) {
  let minX = Infinity;
  let minY = Infinity;
  let maxX = -Infinity;
  let maxY = -Infinity;

  poly.forEach((feat) => feat.cubics.forEach((c) => {
    let k;

    for (k = 0; k <= 200; ++k) {
      const p = at(c, k / 200);

      minX = Math.min(minX, p.x);
      minY = Math.min(minY, p.y);
      maxX = Math.max(maxX, p.x);
      maxY = Math.max(maxY, p.y);
    }
  }));
  const w = maxX - minX;
  const h = maxY - minY;
  const side = Math.max(w, h);
  const ox = (side - w) / 2 - minX;
  const oy = (side - h) / 2 - minY;

  return transformed(poly, (p) => ({ x: (p.x + ox) / side, y: (p.y + oy) / side }));
}

// The cubics as points: each flattened to steps pieces, a straight one to a
// line. The start of every cubic is the end of the one before it.
function flatten(poly, steps) {
  const pts = [];

  poly.forEach((feat) => feat.cubics.forEach((c) => {
    const flat = c[0].x === c[3].x && c[0].y === c[3].y;
    const isLine = Math.abs(dist(sub(lerp(c[0], c[3], 1 / 3), c[1]))) < 1e-9 &&
      Math.abs(dist(sub(lerp(c[0], c[3], 2 / 3), c[2]))) < 1e-9;
    let k;

    if (flat) return;
    for (k = 0; k < (isLine ? 1 : steps); ++k) {
      pts.push(at(c, k / (isLine ? 1 : steps)));
    }
  }));
  return pts;
}

// The most steps a cubic gets for the shape to stay under MAX_POINTS.
function flattened(poly) {
  let steps;

  for (steps = 16; steps > 1; --steps) {
    const pts = flatten(poly, steps);

    if (pts.length <= MAX_POINTS) return pts;
  }
  return flatten(poly, 1);
}

function svg(pts) {
  const num = (v) => (Math.round(v * SIZE * 100) / 100).toString();
  const points = pts.map((p) => num(p.x) + "," + num(p.y)).join(" ");

  return '<svg xmlns="http://www.w3.org/2000/svg" width="' + SIZE +
    '" height="' + SIZE + '" viewBox="0 0 ' + SIZE + " " + SIZE +
    '" fill="currentColor" stroke="none">\n  <polygon points="' + points +
    '"/>\n</svg>\n';
}

// A superellipse, |x|^n + |y|^n = 1 in the unit square, as points: n 2 is a
// circle, 4 the squircle, more is squarer. Not from MaterialShapes; the iOS
// continuous corner is near n 5. Written as a polygon of POINTS points,
// each angle's point put on the curve, the first at the top.
const SUPER_POINTS = 144;

function superellipse(n) {
  const pts = [];
  let i;

  for (i = 0; i < SUPER_POINTS; ++i) {
    const t = -Math.PI / 2 + 2 * Math.PI * i / SUPER_POINTS;
    const c = Math.cos(t);
    const s = Math.sin(t);

    pts.push({
      x: 0.5 + 0.5 * Math.sign(c) * Math.pow(Math.abs(c), 2 / n),
      y: 0.5 + 0.5 * Math.sign(s) * Math.pow(Math.abs(s), 2 / n),
    });
  }
  return pts;
}

const R = (radius, smoothing) => ({ radius, smoothing: smoothing || 0 });
// Matrix().rotateZ(-90f): (x, y) to (y, -x).
const rotateNeg90 = (p) => ({ x: p.y, y: -p.x });

const shapes = {
  // MaterialShapes.Square: rectangle(1, 1, cornerRound30)
  "square": () => normalized(rectangle(1, 1, R(0.3))),
  // MaterialShapes.Cookie9Sided: star(9, innerRadius .8, cornerRound50)
  // rotated by -90
  "cookie9": () => normalized(transformed(star(9, 1, 0.8, R(0.5)), rotateNeg90)),
  // MaterialShapes.Cookie12Sided: star(12, innerRadius .8, cornerRound50)
  // rotated by -90
  "cookie12": () => normalized(transformed(star(12, 1, 0.8, R(0.5)), rotateNeg90)),
  // MaterialShapes.Sunny: star(8, innerRadius .8, cornerRound15)
  "sunny": () => normalized(star(8, 1, 0.8, R(0.15))),
  // The cover's shape, which now playing's cover and every mini player's
  // wear from the one file shape-cover.svg: the squircle. A stand-in; to
  // change it, change this line to another of these shapes.
  "cover": () => superellipse(5),
  // The squircle, n 5. squircle-soft and circle are the options a person can
  // choose between; rounded-square is a rectangle with its corners round at
  // 16% of the side.
  "squircle": () => superellipse(5),
  "squircle-soft": () => superellipse(3),
  "circle": () => superellipse(2),
  "rounded-square": () => normalized(rectangle(1, 1, R(0.16))),
};

// What is made when no name is given: the shapes the skin ships.
const SHIPPED = ["square", "cookie9", "cover"];

function main() {
  const out = process.argv[2];
  const names = process.argv.length > 3 ? process.argv.slice(3) : SHIPPED;

  if (!out) {
    console.error("usage: node tools/cut-material-shapes.js OUTDIR [name ...]");
    process.exit(2);
  }
  fs.mkdirSync(out, { recursive: true });
  names.forEach((name) => {
    if (!shapes[name]) {
      console.error("no shape " + name + "; there are " + Object.keys(shapes).join(", "));
      process.exit(2);
    }
    const made = shapes[name]();
    // A rounded polygon is flattened; a superellipse already is points.
    const pts = made[0].cubics ? flattened(made) : made;

    fs.writeFileSync(path.join(out, "shape-" + name + ".svg"), svg(pts));
    console.log("shape-" + name + ".svg: " + pts.length + " points");
  });
}

main();
