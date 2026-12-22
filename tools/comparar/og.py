"""El CROSS†CHANNEL original sin ventana, con lectura de memoria y entrada sintética.

    with Original(save=None, log='og.log') as g:
        g.u32(g.PC_PTR); g.enter(); g.clic(x, y)

- gamescope --backend headless a 60 Hz (Xwayland con GPU, así anda DXVK) y GE-Proton10-32 sin el
  contenedor de umu, para que el juego sea descendiente de este proceso y se pueda leer /proc/PID/mem
  (kernel.yama.ptrace_scope = 1).
- Prefijo clonado CCRT_OG_DIR (con un enlace a la carpeta del juego instalado): el
  savedata.bin es el de ese prefijo, nunca el del usuario. save=archivo lo copia antes de arrancar; sin
  save arranca de cero.
"""
import os, re, shutil, signal, struct, subprocess, time

def _local():
    # tools/local.sh (no va al repo): líneas «export VAR=valor» con las rutas de esta máquina
    p = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'local.sh')
    if os.path.exists(p):
        for l in open(p):
            m = re.match(r'\s*export\s+(\w+)=["\']?([^"\'\n]*)', l)
            if m and m[1] not in os.environ: os.environ[m[1]] = os.path.expandvars(os.path.expanduser(m[2]))
_local()

def _var(nombre):
    if not os.environ.get(nombre): raise SystemExit(f'falta {nombre} (ver tools/local.sh.ejemplo)')
    return os.environ[nombre]

O = _var('CCRT_OG_DIR')
JUEGO = f'{O}/pfx/drive_c/Program Files (x86)/WILLPLUS/CROSS†CHANNEL～FINAL COMPLETE～'
SAVE_DIR = f'{O}/pfx/drive_c/users/steamuser/AppData/Roaming/WillPlus/CrossChannel/VER_100'
SINK = 'ccrt_og_nulo'
PROTON = _var('CCRT_PROTON')


class Original:
    # direcciones de cc.exe (base 0x400000)
    PC_PTR, SCRIPT = 0x6982b78, 0xc14b20   # puntero del guion; sn.dec cargado en 0xc14b20
    TEXT_LEFT = 0x6982518                  # cuadros de texto que faltan aparecer
    STATE = 0x698298c                      # estado del motor en el juego (4 = elección)
    NOPT = 0x6981e4c                       # opciones visibles de la elección
    MODE, SUB = 0x514a9c, 0x514a98         # modo (0 logo, 1 título, 13 juego) y su paso
    TITLE_STATE = 0x6982bc0
    LAYERS, FLAGS, WORDS, SLOT = 0x69827f8, 0x6982b28, 0x6982a28, 0x67d5e90

    pantalla = (int(os.environ.get('OG_W', 1920)), int(os.environ.get('OG_H', 1080)))

    def __init__(self, save=None, log=os.devnull, extra_env=None, xvfb=False):
        # xvfb=True: Xvfb en vez de gamescope (como og.sh; sin Vulkan, así que con wined3d)
        self.save, self.log, self.extra_env, self.xvfb = save, log, extra_env or {}, xvfb

    def __enter__(self):
        shutil.rmtree(os.path.dirname(SAVE_DIR), ignore_errors=True)
        if self.save:
            os.makedirs(SAVE_DIR)
            shutil.copy(self.save, f'{SAVE_DIR}/savedata.bin')
        env = {k: v for k, v in os.environ.items() if k not in ('DISPLAY', 'WAYLAND_DISPLAY')}
        # audio a un sink nulo propio (nunca a los parlantes): PULSE_SINK para winepulse y PIPEWIRE_NODE
        # para el ALSA de PipeWire; su monitor sirve para grabar lo que suena (sonido.py)
        self._sink_mod = None
        if subprocess.run(['pactl', 'list', 'short', 'sinks'], capture_output=True, text=True).stdout.find(SINK) < 0:
            r = subprocess.run(['pactl', 'load-module', 'module-null-sink', f'sink_name={SINK}',
                                f'sink_properties=device.description={SINK}'], capture_output=True, text=True)
            self._sink_mod = r.stdout.strip() or None
        env.update(STEAM_COMPAT_DATA_PATH=O, STEAM_COMPAT_CLIENT_INSTALL_PATH=f'{O}/steam',
                   PULSE_SINK=SINK, PIPEWIRE_NODE=SINK, LC_ALL='ja_JP.UTF-8', TZ='Asia/Tokyo')
        env.update(self.extra_env)
        os.makedirs(f'{O}/steam', exist_ok=True)
        # el original no limita los cuadros: va a la frecuencia de la pantalla (OG_HZ, 60 por defecto). Su
        # lógica es por cuadro, así que más Hz (og_ruta.py usa 240) acelera sin cambiar el estado, salvo las
        # esperas de carga de CRI
        if self.xvfb:
            env.update(PROTON_USE_WINED3D='1')
            env.update(self.extra_env)
            cmd = ['sh', '-c', 'Xvfb :78 -screen 0 1920x1200x24 -nolisten tcp >/dev/null 2>&1 & sleep 1; '
                   'DISPLAY=:78 exec "$0" run "$1"', PROTON, f'{JUEGO}/cc.exe']
        else:
            cmd = ['gamescope', '--backend', 'headless', '-W', str(self.pantalla[0]), '-H', str(self.pantalla[1]),
                   '-w', str(self.pantalla[0]), '-h', str(self.pantalla[1]), '-r', os.environ.get('OG_HZ', '60'), '--', PROTON, 'run',
                   f'{JUEGO}/cc.exe']
        self.p = subprocess.Popen(cmd,
                                  cwd=JUEGO, env=env, stdout=open(self.log, 'w'), stderr=subprocess.STDOUT,
                                  start_new_session=True)
        try:
            for _ in range(120):
                time.sleep(1)
                if self._buscar(): break
            else:
                raise RuntimeError('el juego no arrancó (ver el log)')
            self.mem = open(f'/proc/{self.pid}/mem', 'r+b', buffering=0)
            from Xlib import X, XK, display
            from Xlib.ext import xtest
            self._X, self._xt = X, xtest
            self.xd = display.Display(self.display)
            self._enter = self.xd.keysym_to_keycode(XK.string_to_keysym('Return'))
        except BaseException:
            self.cerrar(); raise
        return self

    def __exit__(self, *_):
        self.cerrar()

    def cerrar(self):
        # gamescopereaper y los procesos de Wine se desprenden del grupo: terminar todo lo que use este
        # prefijo (STEAM_COMPAT_DATA_PATH / WINEPREFIX), y su wineserver
        if getattr(self, '_rec', None):
            self._rec.terminate(); self._rec.wait(5); self._rec = None
        try: os.killpg(self.p.pid, signal.SIGTERM)
        except OSError: pass
        wineserver = os.path.join(os.path.dirname(PROTON), 'files/bin/wineserver')
        subprocess.run([wineserver, '-k'], env=dict(os.environ, WINEPREFIX=f'{O}/pfx'),
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        for sig in (signal.SIGTERM, signal.SIGKILL):
            for pid in self._del_prefijo():
                try: os.kill(pid, sig)
                except OSError: pass
            time.sleep(1)
        try: self.p.wait(5)
        except subprocess.TimeoutExpired: pass
        subprocess.run(['pkill', '-f', 'Xvfb :78'], stderr=subprocess.DEVNULL)
        if getattr(self, '_sink_mod', None):
            subprocess.run(['pactl', 'unload-module', self._sink_mod], stderr=subprocess.DEVNULL)
            self._sink_mod = None

    def _del_prefijo(self):
        r = []
        for t in os.listdir('/proc'):
            if t.isdigit() and int(t) != os.getpid():
                try:
                    env = open(f'/proc/{t}/environ', 'rb').read()
                    cmd = open(f'/proc/{t}/cmdline', 'rb').read()
                except OSError:
                    continue
                if (f'STEAM_COMPAT_DATA_PATH={O}\0'.encode() in env + b'\0' or f'WINEPREFIX={O}'.encode() in env
                        or O.encode() in cmd):
                    r.append(int(t))
        return r

    def vivo(self):
        return self.p.poll() is None

    def _descendientes(self):
        hijos = {}
        for t in os.listdir('/proc'):
            if t.isdigit():
                try:
                    pp = int(open(f'/proc/{t}/stat').read().rsplit(')', 1)[1].split()[1])
                    hijos.setdefault(pp, []).append(int(t))
                except (OSError, ValueError, IndexError):
                    pass
        r, q = [], [self.p.pid]
        while q:
            x = q.pop(); r += hijos.get(x, []); q += hijos.get(x, [])
        return r

    def _buscar(self):
        for d in self._descendientes():
            try:
                cmd = open(f'/proc/{d}/cmdline', 'rb').read()
                if cmd.split(b'\0')[0].lower().endswith(b'cc.exe') and 'cc.exe' in open(f'/proc/{d}/maps').read():
                    envs = dict(e.split(b'=', 1) for e in open(f'/proc/{d}/environ', 'rb').read().split(b'\0') if b'=' in e)
                    if envs.get(b'DISPLAY'):
                        self.pid, self.display = d, envs[b'DISPLAY'].decode()
                        return True
            except OSError:
                pass
        return False

    # memoria
    def rd(self, va, n):
        self.mem.seek(va); return self.mem.read(n)
    def wr32(self, va, v):
        self.mem.seek(va); self.mem.write(struct.pack('<I', v & 0xffffffff))
    def u32(self, va): return struct.unpack('<I', self.rd(va, 4))[0]
    def i32(self, va): return struct.unpack('<i', self.rd(va, 4))[0]
    def pc(self):
        p = self.u32(self.PC_PTR)
        return p - self.SCRIPT if p else None
    def estado(self):
        """registro de 0x618 bytes, el mismo formato que vm_dump_state de ccrt"""
        return (struct.pack('<I', self.pc() or 0) + self.rd(self.LAYERS, 0x180) + self.rd(self.FLAGS, 16)
                + self.rd(self.WORDS, 256) + self.rd(self.SLOT, 900))

    # entrada (XTest en el Xwayland de gamescope)
    def enter(self):
        X, xt = self._X, self._xt
        xt.fake_input(self.xd, X.KeyPress, self._enter); self.xd.sync(); time.sleep(0.05)
        xt.fake_input(self.xd, X.KeyRelease, self._enter); self.xd.sync()

    def captura(self, archivo):
        """un cuadro de la salida de gamescope (su stream de PipeWire) como PNG; False si no hay stream"""
        import re
        m = re.findall(r'stream available on node ID: (\d+)', open(self.log, errors='replace').read())
        if not m: return False
        r = subprocess.run(['gst-launch-1.0', '-q', 'pipewiresrc', f'path={m[-1]}', 'num-buffers=1', '!',
                            'videoconvert', '!', 'pngenc', '!', 'filesink', f'location={archivo}'],
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=20)
        return r.returncode == 0

    def grabar_audio(self, prefijo):
        """Graba el monitor del sink nulo en prefijo.f32 (float32 estéreo 48 kHz, crudo) y devuelve el
        instante de arranque (time.time()). Desmutea solo las entradas que van al sink nulo (WirePlumber
        recuerda el mute por aplicación), así que nada llega a los parlantes."""
        import json
        for _ in range(50):
            ent = json.loads(subprocess.run(['pactl', '-f', 'json', 'list', 'sink-inputs'], capture_output=True,
                                            text=True).stdout or '[]')
            sinks = {s['index']: s['name'] for s in json.loads(subprocess.run(
                ['pactl', '-f', 'json', 'list', 'sinks'], capture_output=True, text=True).stdout or '[]')}
            mias = [e for e in ent if sinks.get(e.get('sink')) == SINK]
            if mias: break
            time.sleep(0.2)
        for e in mias:
            subprocess.run(['pactl', 'set-sink-input-mute', str(e['index']), '0'])
        self._rec = subprocess.Popen(['parecord', '--raw', '--format=float32le', '--channels=2', '--rate=48000',
                                      f'--device={SINK}.monitor', f'{prefijo}.f32'],
                                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        return time.time()

    def tecla(self, nombre, abajo):
        """apretar (abajo=True) o soltar una tecla por su keysym de X (Control_L, Return...)"""
        from Xlib import XK
        X, xt = self._X, self._xt
        k = self.xd.keysym_to_keycode(XK.string_to_keysym(nombre))
        xt.fake_input(self.xd, X.KeyPress if abajo else X.KeyRelease, k); self.xd.sync()

    def origen(self):
        """posición en pantalla del área de cliente de la ventana del juego"""
        def buscar(w):
            for c in w.query_tree().children:
                try:
                    if (c.get_wm_name() or '').startswith('CROSS') and c.get_attributes().map_state == self._X.IsViewable:
                        return c
                except Exception:
                    continue
                r = buscar(c)
                if r: return r
        w = buscar(self.xd.screen().root)
        if not w: return 0, 0
        # el cliente es el hijo de 1280x720 (Wine pone la superficie de dibujo como subventana)
        for c in [w] + list(w.query_tree().children):
            g = c.get_geometry()
            if (g.width, g.height) == (1280, 720):
                t = c.translate_coords(self.xd.screen().root, 0, 0)
                return -t.x, -t.y
        t = w.translate_coords(self.xd.screen().root, 0, 0)
        return -t.x, -t.y

    def clic(self, x, y, boton=1):
        """x, y en coordenadas del juego (1280x720)"""
        X, xt = self._X, self._xt
        ox, oy = self.origen()
        x, y = x + ox, y + oy
        xt.fake_input(self.xd, X.MotionNotify, x=x, y=y); self.xd.sync(); time.sleep(0.1)
        xt.fake_input(self.xd, X.ButtonPress, boton); self.xd.sync(); time.sleep(0.05)
        xt.fake_input(self.xd, X.ButtonRelease, boton); self.xd.sync()
