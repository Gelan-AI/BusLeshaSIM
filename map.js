const ACCENT = '#d4f65f';
const ROAD_STYLES = [
  ['#353d49', .35], ['#36404c', .55], ['#424d5a', .75],
  ['#4b5968', 1.0], ['#576577', 1.35], ['#657486', 1.65], ['#535565', .8],
];

export function sizing(canvas) {
  const box = canvas.getBoundingClientRect();
  const ratio = Math.min(window.devicePixelRatio || 1, 2);
  const width = Math.max(1, box.width);
  const height = Math.max(1, box.height);
  return { width, height, ratio };
}

function prepare(canvas, size) {
  const { width, height, ratio } = size;
  const w = Math.round(width * ratio);
  const h = Math.round(height * ratio);
  if (canvas.width !== w || canvas.height !== h) {
    canvas.width = w;
    canvas.height = h;
  }
  const context = canvas.getContext('2d');
  context.setTransform(ratio, 0, 0, ratio, 0, 0);
  return context;
}

function path(context, points, toScreen) {
  context.moveTo(...toScreen(points[0]));
  for (let i = 1; i < points.length; i++) context.lineTo(...toScreen(points[i]));
}

const meters = value => new Intl.NumberFormat('ru-RU', { maximumFractionDigits: 1 }).format(value);

function paintMap(context, size, view, map, route, position, endpoints = true) {
  const { width, height } = size;
  const { x, z, zoom } = view;
  const ground = (p) => [(p[0] - x) * zoom + width / 2, (p[1] - z) * zoom + height / 2];
  const extent = [x - width / (2 * zoom), z - height / (2 * zoom), x + width / (2 * zoom), z + height / (2 * zoom)];
  const visible = box => box[0] < extent[2] && box[1] < extent[3] && box[2] > extent[0] && box[3] > extent[1];
  context.fillStyle = '#242b36';
  context.fillRect(0, 0, width, height);
  if (!map || !route) return;

  for (const [layer, colors] of [[map.land, ['#252c37', '#253239', '#282c37', '#2d3542']], [map.water, ['#1a394b']]]) {
    for (const [kind, box, points] of layer) {
      if (!visible(box)) continue;
      context.beginPath();
      path(context, points, ground);
      context.fillStyle = colors[kind];
      context.fill();
    }
  }

  context.strokeStyle = '#b7ccd30b';
  context.lineWidth = 1;
  context.beginPath();
  const grid = zoom < .04 ? 2500 : zoom < .12 ? 1000 : 500;
  for (let e = Math.ceil(extent[0] / grid) * grid; e < extent[2]; e += grid) {
    const [sx] = ground([e, 0]);
    context.moveTo(sx, 0);
    context.lineTo(sx, height);
  }
  for (let n = Math.ceil(extent[1] / grid) * grid; n < extent[3]; n += grid) {
    const [, sy] = ground([0, n]);
    context.moveTo(0, sy);
    context.lineTo(width, sy);
  }
  context.stroke();

  context.lineCap = 'round';
  context.lineJoin = 'round';
  for (const kind of [6, 0, 1, 2, 3, 4, 5]) {
    const [color, weight] = ROAD_STYLES[kind];
    const roads = map.roadsByKind[kind];
    context.beginPath();
    for (const [,,box,points] of roads) {
      if (visible(box)) path(context, points, ground);
    }
    context.strokeStyle = color;
    context.lineWidth = weight * Math.max(.77, Math.min(1.9, zoom * 10));
    context.stroke();
  }

  if (endpoints) {
    context.textAlign = 'center';
    context.textBaseline = 'middle';
    const used = [];
    const labels = map.labels.filter(([,kind]) => kind !== 'city' && kind !== 'village');
    for (const [name, kind, point] of labels) {
      const [sx, sy] = ground(point);
      if (sx < 36 || sx > width - 59 || sy < 62 || sy > height - 31 || used.some(([px,py]) => Math.abs(px-sx) < 126 && Math.abs(py-sy) < 28)) continue;
      if (kind === 'neighbourhood' && zoom < .035) continue;
      used.push([sx, sy]);
      context.font = (kind === 'suburb' ? '650 10px' : '550 9px') + ' Golos, sans-serif';
      context.fillStyle = kind === 'suburb' ? '#9eaab9' : '#8996a9';
      context.fillText(kind === 'suburb' ? name.toUpperCase() : name, sx, sy, 150);
    }
  }

  const shade = context.createRadialGradient(width*.52,height*.46,Math.min(width,height)*.1,width*.53,height*.51,Math.max(width,height)*.68);
  shade.addColorStop(0, '#11182700');
  shade.addColorStop(1, '#10172055');
  context.fillStyle = shade;
  context.fillRect(0,0,width,height);

  context.beginPath();
  path(context, route.geometry, ground);
  context.strokeStyle = '#122219';
  context.lineWidth = endpoints ? 7 : 6;
  context.stroke();
  context.strokeStyle = ACCENT;
  context.lineWidth = endpoints ? 3.2 : 2.5;
  context.stroke();

  route.stops.forEach((stop, i) => {
    const [sx, sy] = ground(stop.point);
    const terminal = i === 0 || i === route.stops.length - 1;
    context.beginPath();
    context.arc(sx, sy, terminal ? 6.5 : 2.65, 0, Math.PI * 2);
    context.fillStyle = terminal ? '#1e2924' : '#f1f5dd';
    context.fill();
    context.strokeStyle = terminal ? ACCENT : '#393f2e';
    context.lineWidth = terminal ? 2 : 1;
    context.stroke();
    if (!terminal || !endpoints || sx < 0 || sx > width || sy < 0 || sy > height) return;
    const label = i === 0 ? route.start : route.end;
    context.font = '650 11px Golos, sans-serif';
    const tagWidth = Math.max(55, context.measureText(label).width + 20);
    const bx = Math.max(9, Math.min(width - tagWidth - 9, sx - tagWidth / 2));
    const by = sy < 37 ? sy + 13 : sy - 37;
    context.beginPath();
    context.roundRect(bx, by, tagWidth, 24, 5);
    context.fillStyle = '#131a22';
    context.fill();
    context.strokeStyle = '#758743';
    context.lineWidth = 1;
    context.stroke();
    context.textAlign = 'center';
    context.textBaseline = 'middle';
    context.fillStyle = '#f2f6e5';
    context.fillText(label, bx + tagWidth / 2, by + 12);
  });

  if (position) {
    const [sx, sy] = ground(position);
    context.beginPath();
    context.arc(sx, sy, 5, 0, Math.PI * 2);
    context.fillStyle = '#fff';
    context.fill();
    context.strokeStyle = '#415933';
    context.lineWidth = 2;
    context.stroke();
  }
}

export function prepareMap(raw) {
  raw.roadsByKind = ROAD_STYLES.map((_, i) => raw.roads.filter(road => road[0] === i));
  return raw;
}

export class DispatchMap {
  constructor(canvas, scale) {
    this.canvas = canvas;
    this.scale = scale;
    this.view = { x: 0, z: 0, zoom: .05 };
    this.frame = 0;
    new ResizeObserver(() => this.draw()).observe(canvas);
    let anchor = null;
    canvas.addEventListener('pointerdown', event => {
      if (event.button !== 0) return;
      anchor = [event.clientX, event.clientY, this.view.x, this.view.z];
      canvas.setPointerCapture(event.pointerId);
      canvas.classList.add('dragging');
    });
    canvas.addEventListener('pointermove', event => {
      if (!anchor) return;
      this.view.x = anchor[2] - (event.clientX - anchor[0]) / this.view.zoom;
      this.view.z = anchor[3] - (event.clientY - anchor[1]) / this.view.zoom;
      this.draw();
    });
    const up = () => { anchor = null; canvas.classList.remove('dragging'); };
    canvas.addEventListener('pointerup', up);
    canvas.addEventListener('pointercancel', up);
    canvas.addEventListener('wheel', event => {
      event.preventDefault();
      this.zoom(Math.exp(-event.deltaY * .0014), event.offsetX, event.offsetY);
    }, { passive: false });
  }
  setRoute(route) {
    this.route = route;
    this.fit();
  }
  fit() {
    if (!this.route) return;
    const { width, height } = sizing(this.canvas);
    const [x0, z0, x1, z1] = this.route.bounds;
    this.view = {
      x: (x0 + x1) / 2, z: (z0 + z1) / 2,
      zoom: Math.min((width * .79) / (x1 - x0), (height * .69) / (z1 - z0), .13),
    };
    this.draw();
  }
  zoom(factor, px, py) {
    const { width, height } = sizing(this.canvas);
    const previous = this.view.zoom;
    const zoom = Math.min(.95, Math.max(.013, previous * factor));
    this.view.x += ((px ?? width / 2) - width / 2) * (1 / previous - 1 / zoom);
    this.view.z += ((py ?? height / 2) - height / 2) * (1 / previous - 1 / zoom);
    this.view.zoom = zoom;
    this.draw();
  }
  focus(point) {
    this.view = { x: point[0], z: point[1], zoom: Math.max(.25, this.view.zoom) };
    this.draw();
  }
  draw() {
    if (this.frame) return;
    this.frame = requestAnimationFrame(() => {
      this.frame = 0;
      const size = sizing(this.canvas);
      paintMap(prepare(this.canvas, size), size, this.view, this.map, this.route);
      const distance = [25, 50, 100, 200, 500, 1000, 2000, 4000, 8000].find(n => this.view.zoom * n > 38) || 8000;
      this.scale.innerHTML = (distance >= 1000 ? meters(distance / 1000) + ' км' : distance + ' м') + '<i></i>';
      this.scale.style.minWidth = Math.round(this.view.zoom * distance + 12) + 'px';
    });
  }
}

export function drawMinimap(canvas, map, route, x, z) {
  const size = sizing(canvas);
  paintMap(prepare(canvas, size), size, { x, z, zoom: .28 }, map, route, [x, z], false);
}
