// ccrt en el navegador: se incluye dentro del módulo de Emscripten (--pre-js), así ve FS, IDBFS y
// callMain. Los archivos del juego no se copian: plat.c los lee de a pedazos con Module.ccrtArchivos.
//   - Carpeta elegida por el usuario (<input webkitdirectory>): File.slice.
//   - ?juego=<url>: un servidor con <url>/lista.json ([{ruta, tam}]) y pedidos Range (pruebas, red local).
// Las partidas y ccrt.ini van en /ccrt/, guardada en IndexedDB. El texto de la página va a #texto, donde
// Yomitan lo puede leer (las últimas 50 líneas).
Module.ccrtArchivos = new Map();
Module.canvas = document.getElementById('canvas');
Module.print = (t) => console.log(t);
Module.printErr = (t) => console.warn(t);
window.addEventListener('unhandledrejection', (e) => console.error('ccrt: promesa rechazada:', e.reason));

let ccrtPendiente = null;
Module.ccrtPersistir = () => {   // varias escrituras seguidas: una sola copia a IndexedDB
    clearTimeout(ccrtPendiente);
    ccrtPendiente = setTimeout(() => FS.syncfs(false, (e) => { if (e) console.warn('ccrt: IndexedDB', e); }), 300);
};
// La línea actual va abajo del juego (fuera de pantalla completa) y al historial (las últimas 300); los dos
// los puede leer Yomitan
Module.ccrtTexto = (t) => {
    const l = document.getElementById('linea');
    if (l) l.textContent = t;
    const d = document.getElementById('lineas');
    if (!d) return;
    const abajo = d.scrollTop + d.clientHeight >= d.scrollHeight - 8;   // si estaba al final, sigue al final
    const p = document.createElement('p');
    p.textContent = t;
    d.appendChild(p);
    while (d.childElementCount > 300) d.firstElementChild.remove();
    if (abajo) d.scrollTop = d.scrollHeight;
};

// Pantalla completa e historial desde la página: requestFullscreen solo anda dentro del evento del
// usuario, y SDL atiende las teclas un cuadro después. F y T se atienden acá y no le llegan al juego
// (se registra antes que SDL, en la captura).
function ccrtPantallaCompleta() {
    const j = document.getElementById('juego');
    if (document.fullscreenElement) document.exitFullscreen();
    else j.requestFullscreen({navigationUI: 'hide'}).catch((e) => console.warn('ccrt: pantalla completa', e));
}
function ccrtHistorial(abrir) {
    const h = document.getElementById('historial');
    const a = abrir === undefined ? !h.classList.contains('abierto') : abrir;
    h.classList.toggle('abierto', a);
    if (a) { const d = document.getElementById('lineas'); d.scrollTop = d.scrollHeight; }
    else Module.canvas.focus();
}
window.addEventListener('keydown', (e) => {
    if (document.getElementById('juego').hidden || e.ctrlKey || e.altKey || e.metaKey) return;
    if (e.code === 'KeyF') ccrtPantallaCompleta();
    else if (e.code === 'KeyT') ccrtHistorial();
    else if (e.code === 'Escape' && document.getElementById('historial').classList.contains('abierto')) ccrtHistorial(false);
    else return;
    e.preventDefault();
    e.stopImmediatePropagation();
}, true);
window.addEventListener('keyup', (e) => {
    if (['KeyF', 'KeyT'].includes(e.code) && !e.ctrlKey && !e.altKey && !e.metaKey) e.stopImmediatePropagation();
}, true);
document.addEventListener('DOMContentLoaded', () => {
    for (const id of ['b-completa', 'f-completa']) document.getElementById(id).onclick = ccrtPantallaCompleta;
    for (const id of ['b-historial', 'f-historial']) document.getElementById(id).onclick = () => ccrtHistorial();
    document.getElementById('h-cerrar').onclick = () => ccrtHistorial(false);
    document.addEventListener('fullscreenchange', () => {
        document.getElementById('f-completa').textContent = 'Exit fullscreen';
        Module.canvas.focus();
    });
});

function ccrtArrancar() {
    FS.mkdir('/ccrt');
    FS.mount(IDBFS, {}, '/ccrt');
    FS.syncfs(true, (e) => {
        if (e) console.warn('ccrt: IndexedDB', e);
        document.getElementById('inicio').hidden = true;
        document.getElementById('juego').hidden = false;
        Module.canvas.focus();
        // ?args=... agrega argumentos de línea de comandos (p. ej. ?args=-V%200 para ver el OP)
        const q = new URLSearchParams(location.search);
        const extra = q.get('args') ? q.get('args').split(' ').filter(Boolean) : [];
        callMain([...extra, '/juego']);
    });
}

function ccrtDesdeCarpeta(lista) {
    for (const f of lista) {
        const rel = f.webkitRelativePath.split('/').slice(1).join('/');   // sin la carpeta elegida
        Module.ccrtArchivos.set('/juego/' + rel, {
            tam: f.size,
            leer: async (pos, n) => new Uint8Array(await f.slice(pos, pos + n).arrayBuffer()),
        });
    }
}

async function ccrtDesdeServidor(base) {
    const lista = await (await fetch(base + '/lista.json')).json();
    for (const a of lista) {
        Module.ccrtArchivos.set('/juego/' + a.ruta, {
            tam: a.tam,
            leer: async (pos, n) => {
                const r = await fetch(base + '/' + a.ruta.split('/').map(encodeURIComponent).join('/'),
                                      {headers: {Range: `bytes=${pos}-${pos + n - 1}`}});
                return new Uint8Array(await r.arrayBuffer());
            },
        });
    }
}

if (new URLSearchParams(location.search).has('depurar'))
    Module.preRun = [() => { ENV.CCRT_FPS = '1'; }];

Module.onRuntimeInitialized = () => {
    const base = new URLSearchParams(location.search).get('juego');
    if (base) {
        ccrtDesdeServidor(base).then(ccrtArrancar, (e) => console.warn('ccrt: lista.json', e));
        return;
    }
    const sel = document.getElementById('carpeta');
    sel.disabled = false;
    sel.addEventListener('change', () => {
        if (!sel.files.length) return;
        ccrtDesdeCarpeta(sel.files);
        ccrtArrancar();
    });
};
