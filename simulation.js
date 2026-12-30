const clamp = (x, min, max) => Math.min(max, Math.max(min, x));
const angleDelta = (a, b) => Math.atan2(Math.sin(b - a), Math.cos(b - a));

export class Line {
  constructor(points) {
    this.points = points;
    this.distances = [0];
    points.slice(1).forEach(([x, z], i) => {
      this.distances.push(this.distances[i] + Math.hypot(x - points[i][0], z - points[i][1]));
    });
    this.length = this.distances.at(-1);
  }
  indexAt(value) {
    let low = 0;
    let high = this.points.length - 1;
    while (high - low > 1) {
      const mid = (low + high) >> 1;
      if (this.distances[mid] <= value) low = mid;
      else high = mid;
    }
    return low;
  }
  at(distance) {
    const d = clamp(distance, 0, this.length);
    const i = this.indexAt(d);
    const [x, z] = this.points[i];
    const [x2, z2] = this.points[i + 1];
    const t = (d - this.distances[i]) / (this.distances[i + 1] - this.distances[i]);
    return [x + (x2 - x) * t, z + (z2 - z) * t];
  }
  heading(distance, scale = 3) {
    const a = this.at(distance - scale);
    const b = this.at(distance + scale);
    return Math.atan2(b[0] - a[0], b[1] - a[1]);
  }
  project(x, z, around, radius = 30) {
    let best = null;
    const min = this.indexAt(around - radius);
    const max = this.indexAt(around + radius);
    for (let i = min; i <= max; i++) {
      const [x0, z0] = this.points[i];
      const [x1, z1] = this.points[i + 1];
      const dx = x1 - x0;
      const dz = z1 - z0;
      const length = this.distances[i + 1] - this.distances[i];
      const t = clamp(((x - x0) * dx + (z - z0) * dz) / (length * length), 0, 1);
      const px = x0 + t * dx;
      const pz = z0 + t * dz;
      const offset = Math.hypot(x - px, z - pz);
      if (!best || offset < best.offset) best = { x: px, z: pz, offset, progress: this.distances[i] + length * t };
    }
    return best;
  }
}

export class Simulation {
  constructor(route, bus, assist) {
    this.route = route;
    this.bus = bus;
    this.line = new Line(route.geometry);
    this.speed = this.progress = this.stopIndex = this.onboard = this.delivered = this.boarded = this.elapsed = 0;
    this.lane = 0;
    this.heading = this.line.heading(0);
    this.x = route.geometry[0][0];
    this.z = route.geometry[0][1];
    this.doorOpen = false;
    this.exchange = null;
    this.parked = true;
    this.completed = false;
    this.assist = assist;
    this.reached = false;
  }
  get stop() {
    return this.route.stops[this.stopIndex];
  }
  get remaining() {
    return this.stop.at - this.progress;
  }
  get atStop() {
    return Math.abs(this.remaining) < 16 && Math.hypot(this.x - this.stop.point[0], this.z - this.stop.point[1]) < 22 && this.speed < .6;
  }
  get waiting() {
    if (this.stopIndex === this.route.stops.length - 1) return 0;
    return this.stopIndex === 0 ? 9 : 2 + (this.stopIndex * 13 + Number(this.route.number)) % 10;
  }
  get alighting() {
    const last = this.stopIndex === this.route.stops.length - 1;
    return last ? this.onboard : Math.min(this.onboard, this.stopIndex ? 1 + (this.stopIndex * 5) % 7 : 0);
  }
  toggleDoors() {
    if (this.doorOpen) {
      if (this.exchange) return 'Дождитесь окончания посадки и высадки.';
      this.doorOpen = false;
      if (this.reached) {
        this.reached = false;
        this.parked = false;
        if (this.stopIndex === this.route.stops.length - 1) this.completed = true;
        else this.stopIndex++;
      }
      return '';
    }
    if (!this.atStop) return this.speed >= .6 ? 'Для открытия дверей полностью остановитесь.' : 'Откройте двери у отметки остановки.';
    this.speed = 0;
    this.doorOpen = true;
    this.reached = false;
    const off = this.alighting;
    const on = Math.min(this.waiting, this.bus.capacity - this.onboard + off);
    this.exchange = { off, on, timer: .45, totalOff: off, totalOn: on };
    return '';
  }
  recover() {
    this.progress = Math.max(0, this.stop.at - 11);
    [this.x, this.z] = this.line.at(this.progress);
    this.heading = this.line.heading(this.progress);
    this.speed = 0;
    this.lane = 0;
  }
  update(dt, keys) {
    if (this.completed) return;
    this.elapsed += dt;
    if (this.exchange) {
      const e = this.exchange;
      e.timer -= dt;
      if (e.timer <= 0) {
        if (e.off > 0) {
          e.off--;
          this.onboard--;
          this.delivered++;
          e.timer = .29;
        } else if (e.on > 0) {
          e.on--;
          this.onboard++;
          this.boarded++;
          e.timer = .35;
        } else {
          this.reached = true;
          this.exchange = null;
        }
      }
    }
    if (this.doorOpen || this.parked) return;
    const throttle = Number(keys.has('KeyW') || keys.has('ArrowUp'));
    const brake = Number(keys.has('KeyS') || keys.has('ArrowDown') || keys.has('Space'));
    const steer = Number(keys.has('KeyA') || keys.has('ArrowLeft')) - Number(keys.has('KeyD') || keys.has('ArrowRight'));
    this.speed = clamp(this.speed + (throttle * this.bus.acceleration - brake * 4.1 - .16 - .024 * this.speed) * dt, 0, this.bus.maxSpeed / 3.6);
    if (this.speed < .04) return;

    if (this.assist) {
      const cap = this.stop.at + 15;
      this.progress = Math.min(cap, this.progress + this.speed * dt);
      if (this.progress >= cap || this.progress >= this.line.length) this.speed = 0;
      const [x, z] = this.line.at(this.progress);
      const direction = this.line.heading(this.progress, 5);
      this.heading += angleDelta(this.heading, direction) * (1 - Math.exp(-dt * (2.5 + this.speed * .34)));
      this.lane = clamp(this.lane + steer * dt * 1.7, -2.35, 2.35);
      this.lane *= Math.exp(-dt * .5);
      this.x = x + Math.cos(direction) * (this.lane - 1.7);
      this.z = z - Math.sin(direction) * (this.lane - 1.7);
    } else {
      this.heading += steer * Math.min(.95, this.speed * .14) * dt;
      this.x += Math.sin(this.heading) * this.speed * dt;
      this.z += Math.cos(this.heading) * this.speed * dt;
      const road = this.line.project(this.x, this.z, this.progress, 38);
      if (road.offset > 8.5) {
        const grip = Math.min(1, dt * 6);
        this.x += (road.x - this.x) * grip;
        this.z += (road.z - this.z) * grip;
        this.speed = Math.max(0, this.speed - dt * 8);
      }
      this.progress = road.progress;
    }
  }
}
