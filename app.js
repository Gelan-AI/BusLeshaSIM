import { DispatchMap, drawMinimap, prepareMap } from './map.js';
import { Simulation } from './simulation.js';

const $ = id => document.getElementById(id);
const paths = {
  bus:'<path d="M5 17H3V7a3 3 0 0 1 3-3h12a3 3 0 0 1 3 3v10h-2M3 11h18M5 17h14v2a1 1 0 0 1-1 1h-1a1 1 0 0 1-1-1v-2m-8 0v2a1 1 0 0 1-1 1H6a1 1 0 0 1-1-1v-2m1-3h2m8 0h2"/>',
  pin:'<path d="M20 10c0 5-8 11-8 11S4 15 4 10a8 8 0 1 1 16 0Z"/><circle cx="12" cy="10" r="2.5"/>',
  keyboard:'<rect x="2.5" y="5" width="19" height="14" rx="2"/><path d="M6 9h.01M10 9h.01M14 9h.01M18 9h.01M6 13h.01M10 13h.01M14 13h.01M18 13h.01M8 16h8"/>',
  route:'<circle cx="6" cy="18" r="2.5"/><circle cx="18" cy="6" r="2.5"/><path d="M8.5 18h8a3.5 3.5 0 0 0 0-7h-9a3 3 0 0 1 0-6H11"/>',
  left:'<path d="m15 6-6 6 6 6"/>',right:'<path d="m9 6 6 6-6 6"/>',
  play:'<path d="M7 4.7v14.6a.7.7 0 0 0 1.1.6l11-7.3a.7.7 0 0 0 0-1.2l-11-7.3a.7.7 0 0 0-1.1.6Z" fill="currentColor" stroke="none"/>',
  list:'<path d="M9 6h11M9 12h11M9 18h11"/><circle cx="5" cy="6" r=".75"/><circle cx="5" cy="12" r=".75"/><circle cx="5" cy="18" r=".75"/>',
  plus:'<path d="M12 5v14M5 12h14"/>',minus:'<path d="M5 12h14"/>',
  target:'<circle cx="12" cy="12" r="6"/><path d="M12 2v3m0 14v3M2 12h3m14 0h3"/><circle cx="12" cy="12" r="1"/>',
  distance:'<path d="m3 16 13-13 5 5L8 21l-5-5Zm6-6 2 2m1-5 2 2m-8 4 2 2m7-11 2 2"/>',
  check:'<circle cx="12" cy="12" r="9"/><path d="m8 12 2.5 2.5L16 9"/>',
  compass:'<path d="M12 2 6 21l6-4 6 4L12 2Z" fill="currentColor" stroke="none"/>',
  close:'<path d="m6 6 12 12M18 6 6 18"/>',
  pause:'<path d="M9 5v14m6-14v14"/>',
  camera:'<rect x="3" y="6" width="18" height="13" rx="2"/><path d="m8 6 1-2h6l1 2"/><circle cx="12" cy="12.5" r="3"/>',
  door:'<path d="M4 20h16M6 20V4h12v16m-6-16v16M9 11v2m6-2v2"/>',
  users:'<circle cx="9" cy="8" r="3"/><path d="M3 19v-2a4 4 0 0 1 4-4h4a4 4 0 0 1 4 4v2m1-14a3 3 0 0 1 0 6m5 8v-2a4 4 0 0 0-3-4"/>',
};
const icon = name => '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.75" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">'+paths[name]+'</svg>';
document.querySelectorAll('[data-icon]').forEach(el => { el.innerHTML = icon(el.dataset.icon); });

const fleet = [
  {name:'ЛиАЗ-5292', type:'Большой низкопольный', capacity:108, photo:'liaz', length:11.99, color:0x1c5cb2, roof:0x477cbc, maxSpeed:68, acceleration:1.55},
  {name:'Volgabus 5270', type:'Большой низкопольный', capacity:102, photo:'volga', length:11.96, color:0xd9dfdd, roof:0xe1e5df, maxSpeed:70, acceleration:1.65},
  {name:'ПАЗ «Вектор NEXT»', type:'Автобус среднего класса', capacity:53, photo:'paz', length:8.8, color:0x3976b8, roof:0xe4e6df, maxSpeed:73, acceleration:1.88, short:true},
];
const map = new DispatchMap($('city-map'), $('map-scale'));
let routes = [];
let routeIndex = 0;
let busIndex = 0;
let assist = true;
let simulation = null;
let world = null;
let worldData = null;
let frame = 0;
let time = 0;
let lastHud = 0;
let temporary = '';
let temporaryUntil = 0;
let paused = false;
let engine = null;
let muted = false;
const keys = new Set();

function selectedRoute() { return routes[routeIndex]; }
function distance(m) { return m >= 1000 ? (m/1000).toLocaleString('ru-RU',{maximumFractionDigits:1})+' км' : Math.max(0, Math.round(m))+' м'; }
function stopCount(n) {
  const end = n % 10, tens = n % 100;
  return n+' '+(tens > 10 && tens < 20 ? 'остановок' : end === 1 ? 'остановка' : end >= 2 && end <= 4 ? 'остановки' : 'остановок');
}

function renderRoutes() {
  $('route-list').replaceChildren(...routes.map((r,i)=>{
    const button=document.createElement('button');
    button.className='route-item';
    button.setAttribute('aria-pressed',String(i===routeIndex));
    button.innerHTML='<span class="route-number"></span><span class="route-info"><strong></strong><small></small></span><span class="choice-icon">'+icon(i===routeIndex?'check':'right')+'</span>';
    button.querySelector('.route-number').textContent=r.number;
    button.querySelector('strong').textContent=r.start+' → '+r.end;
    button.querySelector('small').textContent=r.description;
    button.addEventListener('click',()=>{
      routeIndex=i;
      renderRoutes();
      $('route-list').children[i].focus({preventScroll:true});
    });
    return button;
  }));
  const r=selectedRoute();
  $('route-distance').textContent=distance(r.distance);
  $('route-stops').textContent=stopCount(r.stops.length);
  $('stop-list').replaceChildren(...r.stops.map(s=>{
    const li=document.createElement('li');
    const button=document.createElement('button');
    button.textContent=s.name;
    button.addEventListener('click',()=>map.focus(s.point));
    li.append(button);
    return li;
  }));
  map.setRoute(r);
}

function renderBus() {
  const bus=fleet[busIndex];
  $('bus-name').textContent=bus.name;
  $('bus-type').textContent=bus.type;
  $('bus-capacity').textContent=bus.capacity+' пассажиров';
  $('bus-photo').src='assets/'+bus.photo+'.webp';
  $('bus-photo').alt='Автобус '+bus.name;
  $('bus-dots').replaceChildren(...fleet.map((option,i)=>{
    const button=document.createElement('button');
    button.setAttribute('aria-label',option.name);
    button.setAttribute('aria-pressed',String(i===busIndex));
    button.addEventListener('click',()=>{busIndex=i;renderBus();$('bus-dots').children[i].focus({preventScroll:true});});
    return button;
  }));
}
function rotateBus(delta) {
  busIndex=(busIndex+fleet.length+delta)%fleet.length;
  renderBus();
}
function showStops(show) {
  $('stop-overlay').hidden=!show;
  $('stops-button').setAttribute('aria-expanded',String(show));
  if(show) $('close-stops').focus();
}
function announce(message) {
  temporary=message;
  temporaryUntil=performance.now()+2350;
}

function sound() {
  try {
    const Context=window.AudioContext||window.webkitAudioContext;
    const context=new Context();
    context.resume().catch(()=>{});
    const gain=context.createGain();
    const filter=context.createBiquadFilter();
    filter.type='lowpass';filter.frequency.value=115;filter.Q.value=.7;
    gain.gain.value=0;
    filter.connect(gain);gain.connect(context.destination);
    const motor=context.createOscillator();motor.type='triangle';motor.frequency.value=32;motor.connect(filter);motor.start();
    const hum=context.createOscillator();hum.type='sine';hum.frequency.value=23;hum.connect(filter);hum.start();
    return {
      update(speed,active){
        const now=context.currentTime;
        motor.frequency.setTargetAtTime(27+speed*3.4,now,.2);
        hum.frequency.setTargetAtTime(19+speed*1.35,now,.2);
        gain.gain.setTargetAtTime(active ? .017+speed*.0011 : 0,now,.11);
      },
      close(){context.close().catch(()=>{});},
    };
  } catch {
    return null;
  }
}

function updateHud(stamp) {
  const sim=simulation;
  const speed=Math.round(sim.speed*3.6);
  $('speed').textContent=speed;
  $('passengers').textContent=sim.onboard+' / '+sim.bus.capacity;
  $('door-state').textContent=sim.doorOpen?'Двери открыты':'Двери закрыты';
  $('drive-progress').textContent=(sim.stopIndex+Number(sim.reached||sim.completed))+' / '+sim.route.stops.length;
  $('stop-index').textContent='ОСТАНОВКА '+(sim.stopIndex+1)+' / '+sim.route.stops.length;
  $('next-stop-name').textContent=sim.stop.name;
  const remaining=sim.remaining;
  let info=remaining < -16 ? 'Остановка позади · R для возврата' : sim.atStop?'У посадочной площадки':distance(Math.abs(remaining));
  if(sim.exchange) info=sim.exchange.off?'Высадка пассажиров':'Посадка пассажиров';
  if(sim.reached) info='Посадка и высадка завершены';
  $('stop-distance').textContent=info;
  $('doors').classList.toggle('ready',sim.doorOpen||sim.atStop);
  $('door-action').textContent=sim.doorOpen?'Закрыть двери':'Открыть двери';
  if(stamp<temporaryUntil) {
    $('drive-toast').textContent=temporary;
  } else if(sim.exchange) {
    $('drive-toast').textContent=sim.exchange.off?'Выходят '+sim.exchange.off+' пасс.':'Входят '+sim.exchange.on+' пасс.';
  } else if(sim.reached) {
    $('drive-toast').textContent='Закройте двери клавишей E';
  } else if(sim.atStop && !sim.doorOpen) {
    $('drive-toast').textContent='Нажмите E, чтобы открыть двери';
  } else if(sim.doorOpen) {
    $('drive-toast').textContent='Движение заблокировано открытыми дверями';
  } else {
    $('drive-toast').textContent='';
  }
  drawMinimap($('minimap'),map.map,sim.route,sim.x,sim.z);
}

function animate(stamp) {
  frame=0;
  if(!simulation||paused) return;
  const dt=Math.min(.5,(stamp-(time||stamp))/1000);
  time=stamp;
  const steps=Math.max(1,Math.ceil(dt/.04));
  for(let i=0;i<steps;i++) simulation.update(dt/steps,keys);
  world.sync(simulation,Math.min(.15,dt)||.016);
  if(stamp-lastHud>75) {
    lastHud=stamp;
    updateHud(stamp);
    engine?.update(simulation.speed,!muted);
  }
  if(simulation.completed) { openPause(true); return; }
  frame=requestAnimationFrame(animate);
}

async function startTrip() {
  const start=$('start');
  if(start.disabled||!routes.length) return;
  start.disabled=true;
  $('load-status').textContent='Загружается 3D-карта…';
  let pendingWorld;
  try {
    const [library,data]=await Promise.all([
      import('./world.js'),
      worldData || fetchJSON('assets/world.json'),
    ]);
    worldData=data;
    pendingWorld=new library.World($('world'),data,selectedRoute(),fleet[busIndex]);
    world=pendingWorld;
    simulation=new Simulation(selectedRoute(),fleet[busIndex],assist);
    $('drive-number').textContent=simulation.route.number;
    $('drive-terminal').textContent=simulation.route.start+' → '+simulation.route.end;
    $('dispatch').hidden=$('footer').hidden=true;
    document.querySelector('.topbar').hidden=true;
    $('drive').hidden=false;
    paused=false;
    engine=sound();
    time=0;
    lastHud=0;
    temporaryUntil=0;
    renderAssist();
    updateHud(performance.now());
    frame=requestAnimationFrame(animate);
    $('load-status').textContent='';
  } catch (error) {
    console.error(error);
    pendingWorld?.dispose();
    simulation=world=null;
    $('dispatch').hidden=$('footer').hidden=false;
    document.querySelector('.topbar').hidden=false;
    $('drive').hidden=true;
    $('load-status').textContent='Рейс не загрузился. Для 3D требуется браузер с поддержкой WebGL.';
  } finally {
    start.disabled=false;
  }
}

function openPause(complete=false) {
  if(!simulation||paused) return;
  paused=true;
  keys.clear();
  cancelAnimationFrame(frame);
  engine?.update(0,false);
  $('trip-title').textContent=complete?'Рейс завершён':'Рейс на паузе';
  const elapsed=Math.max(1,Math.round(simulation.elapsed/60));
  $('trip-message').textContent=complete
    ? 'Маршрут № '+simulation.route.number+' пройден. Остановок '+simulation.route.stops.length+', перевезено пассажиров '+simulation.delivered+', время '+elapsed+' мин.'
    : 'Маршрут № '+simulation.route.number+' · '+simulation.route.start+' → '+simulation.route.end+'.';
  $('resume').hidden=complete;
  $('trip-dialog').showModal();
}
function resumeTrip() {
  if(!simulation||simulation.completed) return;
  $('trip-dialog').close();
  paused=false;
  time=0;
  frame=requestAnimationFrame(animate);
}
function exitTrip() {
  cancelAnimationFrame(frame);
  keys.clear();
  engine?.close();
  engine=null;
  world?.dispose();
  simulation=world=null;
  $('trip-dialog').close();
  $('drive').hidden=true;
  $('dispatch').hidden=$('footer').hidden=false;
  document.querySelector('.topbar').hidden=false;
  map.fit();
  $('start').focus();
}
function switchDoors() {
  if(!simulation||paused) return;
  const message=simulation.toggleDoors();
  if(message) announce(message);
  else temporaryUntil=0;
  updateHud(performance.now());
}
function renderAssist(){
  $('assist').setAttribute('aria-pressed',String(assist));
  $('assist').querySelector('b').textContent=assist?'ВКЛ':'ВЫКЛ';
}
function switchAssist() {
  if(!simulation||paused) return;
  assist=!assist;
  simulation.assist=assist;
  renderAssist();
  announce(assist?'Помощь в поворотах включена':'Ручное управление рулём');
}

const bindings={
  'help':()=>$('help-dialog').showModal(),
  'trip-help':()=>$('help-dialog').showModal(),
  'bus-prev':()=>rotateBus(-1),
  'bus-next':()=>rotateBus(1),
  'zoom-in':()=>map.zoom(1.38),
  'zoom-out':()=>map.zoom(1/1.38),
  'map-reset':()=>map.fit(),
  'stops-button':()=>showStops($('stop-overlay').hidden),
  'close-stops':()=>{showStops(false);$('stops-button').focus();},
  'start':startTrip,
  'pause':()=>openPause(),
  'resume':resumeTrip,
  'exit-trip':exitTrip,
  'camera':()=>world?.cycleCamera(),
  'doors':switchDoors,
  'assist':switchAssist,
};
Object.entries(bindings).forEach(([id,action])=>$(id).addEventListener('click',action));
$('stops-button').setAttribute('aria-expanded','false');
$('trip-dialog').addEventListener('cancel',e=>{e.preventDefault();resumeTrip();});
window.addEventListener('blur',()=>keys.clear());
window.addEventListener('keyup',event=>keys.delete(event.code));
window.addEventListener('keydown',event=>{
  if(!simulation||$('help-dialog').open||$('trip-dialog').open) return;
  if(['ArrowUp','ArrowDown','ArrowLeft','ArrowRight','Space'].includes(event.code)) event.preventDefault();
  keys.add(event.code);
  if(event.repeat) return;
  switch(event.code) {
    case 'Escape':event.preventDefault();openPause();break;
    case 'KeyE':switchDoors();break;
    case 'KeyC':world.cycleCamera();break;
    case 'KeyH':switchAssist();break;
    case 'KeyR':if(!simulation.doorOpen){simulation.recover();announce('Автобус возвращён к остановке.');}break;
    case 'KeyM':muted=!muted;announce(muted?'Звук выключен':'Звук включён');break;
  }
});
function fetchJSON(url) {
  return fetch(url).then(response => {
    if(!response.ok) throw new Error('HTTP '+response.status+' · '+url);
    return response.json();
  });
}

renderBus();
Promise.all([fetchJSON('assets/routes.json'),fetchJSON('assets/overview.json')])
  .then(([available, overview])=>{
    routes=available;
    map.map=prepareMap(overview);
    renderRoutes();
    $('start').disabled=false;
    document.fonts.ready.then(()=>map.draw());
  }).catch((error)=>{
    console.error(error);
    $('load-status').textContent='Не удалось загрузить карту. Перезапустите игру через локальный сервер.';
  });
