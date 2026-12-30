import * as T from './assets/three.module.min.js';

const CHUNK = 320;
const RES = 768;
const ROAD_WIDTH = [1.5, 5, 7, 9.5, 13, 16, 3.5];
const palette = ['#93947a', '#76836b', '#a8a397', '#9c9b89'];
const roofTints = [0x807d72, 0x8d8a82, 0x6f7780, 0x94816e, 0x777e81];
const wallTints = [0xdacdb2, 0xc3b9a2, 0xc4c6bc, 0xb9a894, 0xbab9b5, 0xa2a9a9];
const dummy = new T.Object3D();
const material = (color, roughness = .86) => new T.MeshStandardMaterial({ color, roughness });
const random = (seed) => {
  const num = Math.sin(seed * 139.19 + 39.29) * 43758.5453;
  return num - Math.floor(num);
};

function textureOf(canvas) {
  const texture = new T.CanvasTexture(canvas);
  texture.colorSpace = T.SRGBColorSpace;
  texture.anisotropy = 6;
  return texture;
}

function indexGrid(map) {
  const grid = new Map();
  for (const kind of ['land', 'water', 'roads', 'buildings']) {
    const boxIndex = kind === 'roads' ? 2 : 1;
    for (const entry of map[kind]) {
      const [x0, z0, x1, z1] = entry[boxIndex];
      for (let x = Math.floor((x0 - 20) / CHUNK); x <= Math.floor((x1 + 20) / CHUNK); x++) {
        for (let z = Math.floor((z0 - 20) / CHUNK); z <= Math.floor((z1 + 20) / CHUNK); z++) {
          const key = x + ',' + z;
          if (!grid.has(key)) grid.set(key, { land: [], water: [], roads: [], buildings: [] });
          grid.get(key)[kind].push(entry);
        }
      }
    }
  }
  return grid;
}

function drawPath(context, points) {
  context.moveTo(points[0][0], points[0][1]);
  for (const [x, z] of points.slice(1)) context.lineTo(x, z);
}

function groundTexture(chunkX, chunkZ, tile, coverage, route) {
  const canvas = document.createElement('canvas');
  canvas.width = canvas.height = RES;
  const g = canvas.getContext('2d');
  const scale = RES / CHUNK;
  const left = chunkX * CHUNK;
  const top = chunkZ * CHUNK;
  g.setTransform(scale, 0, 0, scale, -left * scale, -top * scale);
  g.fillStyle = '#939681';
  g.fillRect(left, top, CHUNK, CHUNK);
  function polygon(fill, points) {
    g.beginPath();
    drawPath(g, points);
    g.fillStyle = fill;
    g.fill();
  }
  for (const [kind,, points] of tile.land) polygon(palette[kind], points);
  for (const [,, points] of tile.water) polygon('#688f9c', points);

  g.save();
  g.globalAlpha = .095;
  for (let i = 0; i < 1450; i++) {
    g.fillStyle = random(i + 15) > .5 ? '#e5e3c9' : '#343931';
    const extent = random(i + 99) * 2 + .4;
    g.fillRect(left + random(i + 4) * CHUNK, top + random(i + 9) * CHUNK, extent, extent * .7);
  }
  g.restore();

  const activeRoads = tile.roads.filter(([, , box]) => coverage(box));
  g.lineCap = 'round';
  g.lineJoin = 'round';
  for (const bridge of [0, 1]) {
    const roads = activeRoads.filter((r) => r[1] === bridge);
    for (const road of [0, 6, 1, 2, 3, 4, 5]) {
      g.beginPath();
      for (const [kind,,, points] of roads) if (kind === road) drawPath(g, points);
      const width = ROAD_WIDTH[road];
      g.strokeStyle = road === 6 ? '#7a7167' : '#b0b0a7';
      g.lineWidth = width + (road > 1 && road < 6 ? 3.8 : 1.5);
      g.stroke();
    }
    for (const road of [0, 6, 1, 2, 3, 4, 5]) {
      g.beginPath();
      for (const [kind,,, points] of roads) if (kind === road) drawPath(g, points);
      g.strokeStyle = road === 6 ? '#514f4b' : road === 0 ? '#aaa597' : '#55585b';
      g.lineWidth = ROAD_WIDTH[road];
      g.stroke();
    }
    for (const [kind,,, points] of roads) {
      if (kind < 3 || kind === 6) continue;
      g.beginPath();
      drawPath(g, points);
      g.setLineDash([3.2, 6]);
      g.strokeStyle = '#dad9c5bb';
      g.lineWidth = .15;
      g.stroke();
      g.setLineDash([]);
    }
  }
  if (route.geometry.some(([x,z]) => x >= left - 80 && x <= left + CHUNK + 80 && z >= top - 80 && z <= top + CHUNK + 80)) {
    g.beginPath();
    drawPath(g, route.geometry);
    g.lineWidth = .24;
    g.strokeStyle = '#c2da76a5';
    g.setLineDash([2.4, 7.6]);
    g.stroke();
    g.setLineDash([]);
  }
  return textureOf(canvas);
}

function windowsTexture() {
  const canvas = document.createElement('canvas');
  canvas.width = canvas.height = 256;
  const g = canvas.getContext('2d');
  g.fillStyle = '#eeebe3';
  g.fillRect(0,0,256,256);
  for (let y = 0; y < 256; y += 64) {
    for (let x = 0; x < 256; x += 64) {
      g.fillStyle = random(x + y + x * y) > .45 ? '#8a9ba1' : '#6a7981';
      g.fillRect(x + 13, y + 12, 38, 35);
      g.strokeStyle = '#dcdedc';
      g.lineWidth = 2;
      g.strokeRect(x+13,y+12,38,35);
      g.beginPath();
      g.moveTo(x + 32, y + 12);
      g.lineTo(x + 32, y + 47);
      g.stroke();
      g.fillStyle = '#b7b8ac';
      g.fillRect(x + 10, y + 47, 44, 3);
    }
    g.fillStyle = '#c0bdb2';
    g.fillRect(0,y+60,256,2);
  }
  const texture = textureOf(canvas);
  texture.wrapS = texture.wrapT = T.RepeatWrapping;
  return texture;
}

function pointsInside(x, z, polygon) {
  let inside = false;
  for (let i = 0, j = polygon.length - 1; i < polygon.length; j = i++) {
    const [xi, zi] = polygon[i], [xj, zj] = polygon[j];
    if ((zi > z) !== (zj > z) && x < (xj - xi) * (z - zi) / (zj - zi) + xi) inside = !inside;
  }
  return inside;
}

function buildingMeshes(buildings, walls, roofs) {
  const wall = { position: [], uv: [], color: [] };
  const roof = { position: [], uv: [], color: [] };
  const color = new T.Color();
  function write(target, vertices, uvs, tint) {
    color.setHex(tint);
    for (let i = 0; i < vertices.length; i++) {
      target.position.push(...vertices[i]);
      target.uv.push(...uvs[i]);
      target.color.push(color.r, color.g, color.b);
    }
  }
  for (const [,box, outline] of buildings) {
    if (outline.length < 4) continue;
    const footprint = outline.slice(0, -1);
    const seed = box[0] * 1.27 + box[1] * .83;
    const area = (box[2] - box[0]) * (box[3] - box[1]);
    if (area < 16) continue;
    const floors = area > 210 ? 2 + Math.floor(random(seed + 19) * 8) : 1 + Math.floor(random(seed + 19) * 3);
    const h = Math.min(37, 2.85 * floors + .7);
    const wallTint = wallTints[Math.floor(random(seed + 44) * wallTints.length)];
    const roofTint = roofTints[Math.floor(random(seed + 54) * roofTints.length)];
    footprint.forEach(([ax,az], i) => {
      const [bx,bz] = footprint[(i + 1) % footprint.length];
      const u = Math.max(.25, Math.round(Math.hypot(ax-bx,az-bz) / 3.2) / 4);
      const v = floors / 4;
      const a = [ax,.02,az], b = [bx,.02,bz], c = [bx,h,bz], d = [ax,h,az];
      write(wall,[a,b,c,a,c,d],[[0,0],[u,0],[u,v],[0,0],[u,v],[0,v]],wallTint);
    });
    const contour = footprint.map(([x,z]) => new T.Vector2(x,z));
    const triangles = T.ShapeUtils.triangulateShape(contour, []);
    for (const face of triangles) {
      const corners = face.map(i => [footprint[i][0], h, footprint[i][1]]);
      write(roof,corners,[[0,0],[0,0],[0,0]],roofTint);
    }
  }
  return [[wall,walls],[roof,roofs]].filter(([mesh]) => mesh.position.length).map(([mesh, mat]) => {
    const geo = new T.BufferGeometry();
    for (const [attribute, data] of Object.entries(mesh)) geo.setAttribute(attribute, new T.Float32BufferAttribute(data, attribute === 'uv' ? 2 : 3));
    geo.computeVertexNormals();
    return new T.Mesh(geo, mat);
  });
}

function panelTexture(text, background, color, size = 64) {
  const canvas = document.createElement('canvas');
  canvas.width = 512;
  canvas.height = 128;
  const ctx = canvas.getContext('2d');
  ctx.fillStyle = background;
  ctx.fillRect(0,0,512,128);
  ctx.fillStyle = color;
  ctx.font = '700 '+size+'px Arial';
  ctx.textAlign = 'center';
  ctx.textBaseline = 'middle';
  ctx.fillText(text, 256, 66, 474);
  return textureOf(canvas);
}

function createBus(model, route) {
  const g = new T.Group();
  const length = model.length;
  const width = 2.54;
  const nose = length / 2;
  const boxGeo = new T.BoxGeometry(1,1,1);
  const addBox = (w,h,d,x,y,z,mat,group = g) => {
    const mesh = new T.Mesh(boxGeo,mat);
    mesh.scale.set(w,h,d);
    mesh.position.set(x,y,z);
    group.add(mesh);
    return mesh;
  };
  const paint = material(model.color,.48);
  const roof = material(model.roof,.62);
  const window = new T.MeshStandardMaterial({color:0x263640,roughness:.24,metalness:.27});
  const dark = material(0x191f23);
  const grey = material(0x697077);
  const rubber = material(0x202126,1);
  const bumper = material(0x292f33);
  const frontLight = new T.MeshStandardMaterial({color:0xf5ebd6,emissive:0xf8e5aa,emissiveIntensity:.3});
  const red = new T.MeshStandardMaterial({color:0xa60d22,emissive:0xd90a22,emissiveIntensity:.45});
  const amber = new T.MeshStandardMaterial({color:0xffa41b,emissive:0xf98c13,emissiveIntensity:.26});
  addBox(width-.1,1.05,length-.05,0,1.02,0,paint);
  addBox(width,.22,length-.09,0,1.62,0,model.color === 0x1c5cb2 ? paint : material(0x2e63aa));
  addBox(width-.09,1.22,length-.19,0,2.24,0,dark);
  addBox(width-.08,.22,length-.13,0,2.96,0,roof);
  addBox(width-.45,.22,length*.39,0,3.15,-length*.12,roof);
  addBox(width-.64,.13,length*.28,0,3.3,-length*.12,grey);
  addBox(width-.32,.91,.035,0,2.29,nose-.068,window);
  addBox(width-.49,.83,.038,0,2.22,-nose+.073,window);
  addBox(width-.22,.19,.09,0,.62,nose-.01,bumper);
  addBox(width-.17,.17,.10,0,.64,-nose+.03,bumper);

  const doors = [];
  for (const side of [-1,1]) {
    const x = side * width / 2;
    const panels = model.short ? 5 : 6;
    const gap = (length - .6) / panels;
    for (let i = 0; i < panels; i++) {
      const pos = -nose + .3 + (i + .5) * gap;
      const door = side === -1 && (i === panels - 1 || i === Math.floor(panels/2) || (!model.short && i === 0));
      if (door) {
        addBox(.05,1.82,gap*.78,x,.0+1.52,pos,dark);
        for (const wing of [-1,1]) {
          const panel = new T.Group();
          panel.position.set(x-.04,0,pos + wing * gap * .37);
          addBox(.08,1.72,gap*.36,0,1.56,-wing*gap*.17,window,panel);
          addBox(.09,.07,gap*.35,0,1.17,-wing*gap*.17,paint,panel);
          g.add(panel);
          doors.push([panel,wing]);
        }
      } else {
        addBox(.044,.94,gap-.12,x,2.23,pos,window);
        addBox(.047,.031,gap-.17,x,2.43,pos,grey);
      }
    }
    addBox(.36,.15,.13,side*.88,.94,nose+.007,frontLight);
    addBox(.21,.25,.12,side*.99,1.09,-nose-.015,red);
    addBox(.18,.062,.123,side*.99,1.28,-nose-.015,amber);
    addBox(.37,.079,.084,side*1.35,2.45,nose-.54,bumper);
    addBox(.19,.28,.14,side*1.54,2.36,nose-.55,grey);
    for (const z of [-nose + 2.07,nose - 2.18]) {
      const tire = new T.Mesh(new T.CylinderGeometry(.445,.445,.31,18),rubber);
      tire.rotation.z = Math.PI/2;
      tire.position.set(side*(width/2-.14),.45,z);
      g.add(tire);
      const hub = new T.Mesh(new T.CylinderGeometry(.247,.247,.322,16),grey);
      hub.rotation.z = Math.PI/2;
      hub.position.copy(tire.position);
      g.add(hub);
    }
  }
  const sign = new T.Mesh(new T.PlaneGeometry(1.86,.31),new T.MeshBasicMaterial({map:panelTexture(route.number+'  '+route.end,'#1c2528','#fcb94e',48)}));
  sign.position.set(0,2.81,nose-.047);
  g.add(sign);
  const backSign = new T.Mesh(new T.PlaneGeometry(.72,.23),new T.MeshBasicMaterial({map:panelTexture(route.number,'#172024','#fbb848',80)}));
  backSign.position.set(0,2.67,-nose-.006);
  backSign.rotation.y = Math.PI;
  g.add(backSign);
  const plate = new T.Mesh(new T.PlaneGeometry(.45,.11),new T.MeshBasicMaterial({map:panelTexture('НКЗ  142','#e4e6df','#333638',66)}));
  plate.position.set(0,.82,-nose-.03);
  plate.rotation.y = Math.PI;
  g.add(plate);

  const shadowCanvas = document.createElement('canvas');
  shadowCanvas.width = shadowCanvas.height = 64;
  const context = shadowCanvas.getContext('2d');
  const shade = context.createRadialGradient(32,32,8,32,32,32);
  shade.addColorStop(0,'#1a201bbf');shade.addColorStop(1,'#1a201b00');
  context.fillStyle = shade;context.fillRect(0,0,64,64);
  const shadow = new T.Mesh(new T.PlaneGeometry(5,length+3),new T.MeshBasicMaterial({map:textureOf(shadowCanvas),transparent:true,depthWrite:false,polygonOffset:true,polygonOffsetFactor:-1}));
  shadow.rotation.x = -Math.PI/2;
  shadow.position.y = .025;
  g.add(shadow);
  return { mesh:g, doors, red, door:0 };
}

export class World {
  constructor(target, map, route, bus) {
    this.target = target;
    this.route = route;
    this.scene = new T.Scene();
    this.scene.background = new T.Color('#aec7d5');
    this.scene.fog = new T.FogExp2('#b1c8d2', .00205);
    this.renderer = new T.WebGLRenderer({ antialias:true, powerPreference:'high-performance' });
    const gl = this.renderer.getContext();
    const debugInfo = gl.getExtension('WEBGL_debug_renderer_info');
    const gpu = debugInfo ? gl.getParameter(debugInfo.UNMASKED_RENDERER_WEBGL) : '';
    const software = /swiftshader|llvmpipe|software/i.test(gpu);
    this.renderer.setPixelRatio(software ? .72 : Math.min(window.devicePixelRatio || 1, 1.5));
    this.renderer.setClearColor(0xaec7d5);
    this.renderer.outputColorSpace = T.SRGBColorSpace;
    this.renderer.toneMapping = T.ACESFilmicToneMapping;
    this.renderer.toneMappingExposure = 1.22;
    target.appendChild(this.renderer.domElement);
    this.camera = new T.PerspectiveCamera(61,1,.25,1600);
    this.cameraMode = 0;
    this.smooth = false;
    this.scene.add(new T.HemisphereLight('#e2effd','#8e8974',2.2));
    const sun = new T.DirectionalLight('#fff0d6',2.4);
    sun.position.set(-85,90,-45);
    this.scene.add(sun);
    const base = new T.Mesh(new T.PlaneGeometry(80000,80000),material(0x8e9580));
    base.rotation.x = -Math.PI/2;
    base.position.y = -.05;
    this.scene.add(base);
    this.grid = indexGrid(map);
    this.chunks = new Map();
    this.walls = new T.MeshStandardMaterial({map:windowsTexture(),vertexColors:true,side:T.DoubleSide});
    this.roofs = new T.MeshStandardMaterial({vertexColors:true,side:T.DoubleSide,roughness:1});
    this.treeCrown = new T.IcosahedronGeometry(1,1);
    this.treeTrunk = new T.CylinderGeometry(.14,.2,1.9,5);
    this.treeLeaves = material(0xcfd8bd);
    this.treeBark = material(0x6b5b4b);
    this.vehicle = createBus(bus,route);
    this.scene.add(this.vehicle.mesh);
    this.stopVisual = new T.Group();
    this.scene.add(this.stopVisual);
    this.shownStop = -1;
    this.lastRender = null;
    this.resize = new ResizeObserver(() => {
      const {clientWidth:w,clientHeight:h} = target;
      if (!w || !h) return;
      this.camera.aspect = w/h;
      this.camera.updateProjectionMatrix();
      this.renderer.setSize(w,h,false);
      this.lastRender = null;
    });
    this.resize.observe(target);
  }

  updateChunks(px,pz) {
    const centerX = Math.floor(px/CHUNK), centerZ = Math.floor(pz/CHUNK);
    for (const [name, chunk] of this.chunks) {
      if (Math.abs(chunk.x-centerX) <= 2 && Math.abs(chunk.z-centerZ) <= 2) continue;
      this.scene.remove(chunk.group);
      chunk.clean();
      this.chunks.delete(name);
    }
    const pending = [];
    for (let x = centerX-1; x <= centerX+1; x++) {
      for (let z = centerZ-1; z <= centerZ+1; z++) {
        if (!this.chunks.has(x+','+z)) pending.push([x,z]);
      }
    }
    pending.sort(([x,z],[a,b]) => Math.hypot(x-centerX,z-centerZ)-Math.hypot(a-centerX,b-centerZ));
    for (const [x,z] of pending.slice(0,this.smooth ? 1 : 4)) this.addChunk(x,z);
    return pending.length > 0;
  }

  addChunk(x,z) {
    const key=x+','+z;
    const tile=this.grid.get(key);
    const group=new T.Group();
    this.scene.add(group);
    const own = [];
    if (tile) {
      const hasArea = box => box[0] < (x+1)*CHUNK && box[2] > x*CHUNK && box[1] < (z+1)*CHUNK && box[3] > z*CHUNK;
      const texture = groundTexture(x,z,tile,hasArea,this.route);
      const ground = new T.Mesh(new T.PlaneGeometry(CHUNK,CHUNK),new T.MeshStandardMaterial({map:texture,roughness:1}));
      ground.rotation.x = -Math.PI/2;
      ground.position.set((x+.5)*CHUNK,0,(z+.5)*CHUNK);
      group.add(ground);
      own.push(ground.geometry,ground.material,texture);

      const centerWithin = box => Math.floor((box[0]+box[2])/(2*CHUNK)) === x && Math.floor((box[1]+box[3])/(2*CHUNK)) === z;
      const buildings = tile.buildings.filter(([,box]) => centerWithin(box));
      for (const mesh of buildingMeshes(buildings,this.walls,this.roofs)) {
        group.add(mesh);
        own.push(mesh.geometry);
      }
      const green = tile.land.filter(([kind,box]) => kind === 1 && hasArea(box));
      if (green.length) {
        const leaves = new T.InstancedMesh(this.treeCrown,this.treeLeaves,60);
        const trunks = new T.InstancedMesh(this.treeTrunk,this.treeBark,60);
        let count = 0;
        for (let i=0;i<145 && count<60;i++) {
          const seed = x*193+z*109+i*13;
          const tx=(x+random(seed))*CHUNK, tz=(z+random(seed+34))*CHUNK;
          if (!green.some(([,b,p]) => tx>b[0] && tx<b[2] && tz>b[1] && tz<b[3] && pointsInside(tx,tz,p))) continue;
          if (tile.water.some(([,b,p]) => tx>b[0] && tx<b[2] && tz>b[1] && tz<b[3] && pointsInside(tx,tz,p))) continue;
          if (tile.roads.some(([kind,,b,p]) => kind > 0 && tx>b[0]-7 && tx<b[2]+7 && tz>b[1]-7 && tz<b[3]+7 && p.some(([a,c]) => Math.hypot(a-tx,c-tz)<7))) continue;
          const h=2+random(seed+58)*4.3;
          dummy.position.set(tx,h*.9,tz);dummy.scale.set(h*.54,h*.72,h*.54);dummy.updateMatrix();
          leaves.setMatrixAt(count,dummy.matrix);
          leaves.setColorAt(count,new T.Color().setHSL(.16+random(seed+67)*.13,.22+random(seed+98)*.19,.25+random(seed+76)*.18));
          dummy.position.set(tx,h*.29,tz);dummy.scale.set(1,h*.3,1);dummy.updateMatrix();
          trunks.setMatrixAt(count,dummy.matrix);
          count++;
        }
        leaves.count=trunks.count=count;
        group.add(leaves,trunks);
        own.push(leaves,trunks);
      }
    }
    this.chunks.set(key,{x,z,group,clean:()=>own.forEach(r=>r.dispose())});
  }

  placeStop(sim) {
    if (sim.stopIndex === this.shownStop) return;
    this.shownStop = sim.stopIndex;
    for (const item of [...this.stopVisual.children]) {
      item.traverse(o=> {
        if (!o.isMesh) return;
        o.geometry.dispose();
        o.material.map?.dispose();
        o.material.dispose();
      });
      item.removeFromParent();
    }
    const stop=sim.stop;
    const [x,z]=stop.point;
    const heading=sim.line.heading(stop.at,5);
    const rightX=-Math.cos(heading),rightZ=Math.sin(heading);
    this.stopVisual.position.set(x,0,z);
    const ring = new T.Mesh(new T.RingGeometry(3.2,3.48,36),new T.MeshBasicMaterial({color:0xd5fa65, side:T.DoubleSide,transparent:true,opacity:.88}));
    ring.rotation.x=-Math.PI/2;
    ring.position.set(rightX*1.6,.035,rightZ*1.6);
    this.stopVisual.add(ring);
    const shelter = new T.Group();
    const [sx,sz] = stop.platform;
    const offset=Math.min(13,Math.max(4.5,Math.hypot(sx-x,sz-z)));
    shelter.position.set(rightX*offset,0,rightZ*offset);
    shelter.rotation.y=heading;
    this.stopVisual.add(shelter);
    const box = (w,h,d,xp,yp,zp,c) => {
      const mesh=new T.Mesh(new T.BoxGeometry(w,h,d),material(c));
      mesh.position.set(xp,yp,zp);shelter.add(mesh);return mesh;
    };
    box(1.55, .12, 4.3, 0,2.35,0,0x354854);
    box(.07,2.24,.08,-.66,1.15,-1.89,0x59666e);
    box(.07,2.24,.08,-.66,1.15,1.89,0x59666e);
    box(.06,1.45,3.75,-.7,1.32,0,0x829ba1);
    box(.68,.1,2.65,-.28,.53,0,0x7f6d57);
    box(.08,3.4,.08,.54,1.7,2.9,0x52646b);
    const sign = new T.Mesh(new T.PlaneGeometry(2.86,.71),new T.MeshBasicMaterial({map:panelTexture(sim.route.number+'  '+stop.name,'#2d4d69','#f1f5f0',43),side:T.DoubleSide}));
    sign.position.set(.55,3.23,1.72);sign.rotation.y=Math.PI/2;shelter.add(sign);
    this.people=[];
    const crowd = Math.min(8, sim.waiting);
    for(let i=0;i<crowd;i++){
      const person=new T.Group();
      const colors=[0x414c63,0x8c5349,0x556b51,0x566173,0x776954,0x575258];
      const torso=new T.Mesh(new T.CapsuleGeometry(.18,.48,3,7),material(colors[i%colors.length]));
      const head=new T.Mesh(new T.SphereGeometry(.144,8,6),material(i%2===0?0xc7997e:0xd3a78a));
      const legs=new T.Mesh(new T.BoxGeometry(.23,.7,.21),material(0x3f454a));
      torso.position.y=1.16;head.position.y=1.645;legs.position.y=.38;
      person.add(torso,head,legs);
      person.position.set(.21 + (i%2)*.48,0,(i-3.5)*.8);
      person.rotation.y=i*.26;
      shelter.add(person);
      this.people.push(person);
    }
  }

  cycleCamera() {
    this.cameraMode = (this.cameraMode+1)%3;
    this.smooth = false;
  }

  sync(sim,dt) {
    const expanded = this.updateChunks(sim.x,sim.z);
    const vehicle=this.vehicle;
    const visiblePeople = sim.reached ? 0 : sim.exchange
      ? Math.ceil(sim.exchange.on / Math.max(1,sim.exchange.totalOn) * Math.min(8,sim.waiting))
      : Math.min(8,sim.waiting);
    const visual = [sim.x, sim.z, sim.heading, sim.stopIndex, visiblePeople, this.cameraMode, sim.doorOpen];
    const settlingDoor = Math.abs(Number(sim.doorOpen) - vehicle.door) > .003;
    if (!expanded && !settlingDoor && this.lastRender && this.camera.position.distanceToSquared(this.lastEye) < .001
        && this.look.distanceToSquared(this.lastLook) < .001 && visual.every((value,i)=>value===this.lastRender[i])) return;
    vehicle.mesh.position.set(sim.x,0,sim.z);
    vehicle.mesh.rotation.y=sim.heading;
    vehicle.door += ((sim.doorOpen?1:0)-vehicle.door)*Math.min(1,dt*6.5);
    vehicle.doors.forEach(([door,wing])=>door.rotation.y=wing*vehicle.door*1.35);
    vehicle.red.emissiveIntensity = sim.speed < .6 ? 1.1 : .28;
    this.placeStop(sim);
    this.people.forEach((person,i)=>person.visible=i<visiblePeople);

    const fwd=new T.Vector3(Math.sin(sim.heading),0,Math.cos(sim.heading));
    const side=new T.Vector3(fwd.z,0,-fwd.x);
    const position=new T.Vector3(sim.x,0,sim.z);
    let eye, look;
    if(this.cameraMode === 1){
      eye=position.clone().addScaledVector(fwd,sim.bus.length*.5-.22).addScaledVector(side,-.75);eye.y=2.65;
      look=eye.clone().addScaledVector(fwd,40);look.y=2.2;
    }else if(this.cameraMode === 2){
      eye=position.clone().addScaledVector(fwd,-17).addScaledVector(side,1);eye.y=34;
      look=position.clone().addScaledVector(fwd,22);
    }else{
      eye=position.clone().addScaledVector(fwd,-(sim.bus.length*.5+9)).addScaledVector(side,5.4);eye.y=6.9;
      look=position.clone().addScaledVector(fwd,15);look.y=2.2;
    }
    vehicle.mesh.visible=this.cameraMode!==1;
    if (!this.smooth) {
      this.camera.position.copy(eye);
      this.look=look.clone();
    } else {
      this.camera.position.lerp(eye,1-Math.exp(-dt*5.5));
      this.look.lerp(look,1-Math.exp(-dt*6));
    }
    this.camera.lookAt(this.look);
    this.smooth=true;
    this.renderer.render(this.scene,this.camera);
    this.lastRender=visual;
    this.lastEye=eye;
    this.lastLook=look;
  }

  dispose() {
    this.resize.disconnect();
    for (const chunk of this.chunks.values()) {
      chunk.group.removeFromParent();
      chunk.clean();
    }
    const freed=new Set();
    function dispose(resource) {
      if(resource && !freed.has(resource)){freed.add(resource);resource.dispose();}
    }
    this.scene.traverse(object=>{
      if(!object.isMesh)return;
      dispose(object.geometry);dispose(object.material.map);dispose(object.material);
    });
    [this.walls.map,this.walls,this.roofs,this.treeCrown,this.treeTrunk,this.treeLeaves,this.treeBark].forEach(dispose);
    this.renderer.dispose();
    this.renderer.domElement.remove();
  }
}
