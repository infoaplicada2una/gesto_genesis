"""
pose_osc.py: webcam + MediaPipe Pose Landmarker -> OSC (ofxOsc).

Mensajes que recibe openFrameworks (puerto 9000 por defecto):
  /pose/joints  27 floats: (x, y, visibilidad) x 9 articulaciones, x e y normalizados 0..1.
                x ya viene ESPEJADA (como mirarse en un espejo): "l_" queda a la izquierda de la pantalla.
  /pose/present 0.0  latido (unas 4 veces por segundo) cuando no hay nadie en cuadro.

Orden de articulaciones (el mismo que JointId en PoseInput.h):
  nariz, hombro izq, hombro der, codo izq, codo der, muneca izq, muneca der, cadera izq, cadera der

Contra las pausas ("tirones"):
  - Windows: el proceso sube de prioridad y se le prohibe el modo "eficiencia" (EcoQoS). Sin esto, apenas
    la ventana de openFrameworks queda en pantalla completa, Windows trata a Python como proceso de fondo
    y lo frena a rafagas. Es la causa mas comun de pausas.
  - Camara en MJPG (menos ancho de banda USB; en YUY2 muchas webcams bajan a 5-15 fps) y, opcional,
    exposicion manual (--exposure): con poca luz la webcam alarga la exposicion y baja los fps sola.
  - Un hilo captura, decodifica, reduce y convierte a RGB; el hilo principal solo corre MediaPipe.
  - El modelo se "calienta" antes de arrancar y el recolector de basura de Python no corre durante el bucle.
  - Cada 5 s imprime fps, ms por inferencia, % con persona y la PEOR PAUSA entre cuadros (diagnostico).

Uso (desde la carpeta del proyecto):
  pip install mediapipe opencv-python python-osc
  python python/pose_osc.py --no-preview         # recomendado en la instalacion (menos CPU)
  python python/pose_osc.py                      # con vista previa (q o ESC para salir)
  python python/pose_osc.py --every 1            # 30 Hz en vez de 15 Hz (mas fluido, mas CPU)
  python python/pose_osc.py --exposure -6        # exposicion manual (DirectShow: -4 a -7 suele ir bien)
"""
import argparse
import gc
import sys
import threading
import time
from pathlib import Path

import cv2
import mediapipe as mp
import numpy as np
from mediapipe.tasks import python as mp_tasks
from mediapipe.tasks.python import vision
from pythonosc.udp_client import SimpleUDPClient

ROOT = Path(__file__).resolve().parent.parent
WINDOW = "pose -> OSC"
# Indices de MediaPipe. El ORDEN es parte del contrato con openFrameworks (JointId en PoseInput.h).
JOINTS = (0, 11, 12, 13, 14, 15, 16, 23, 24)
# Huesos de la vista previa (indices dentro de JOINTS)
BONES = ((1, 2), (1, 3), (3, 5), (2, 4), (4, 6), (1, 7), (2, 8), (7, 8))


def boost_process():
    """Windows: prioridad alta, sin modo eficiencia y temporizador de 1 ms. Devuelve una funcion para deshacerlo."""
    if sys.platform != "win32":
        return lambda: None
    try:
        import ctypes

        k32, winmm = ctypes.windll.kernel32, ctypes.windll.winmm
        k32.GetCurrentProcess.restype = ctypes.c_void_p
        k32.SetPriorityClass.argtypes = [ctypes.c_void_p, ctypes.c_ulong]
        k32.SetProcessInformation.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_void_p, ctypes.c_ulong]
        proc = k32.GetCurrentProcess()
        k32.SetPriorityClass(proc, 0x8000)  # ABOVE_NORMAL (HIGH podria dejar sin CPU a openFrameworks)

        class Throttle(ctypes.Structure):
            _fields_ = [("Version", ctypes.c_ulong), ("ControlMask", ctypes.c_ulong), ("StateMask", ctypes.c_ulong)]

        off = Throttle(1, 1, 0)  # ControlMask=1 (velocidad de ejecucion), StateMask=0: sin throttling
        k32.SetProcessInformation(proc, 4, ctypes.byref(off), ctypes.sizeof(off))  # 4 = ProcessPowerThrottling
        winmm.timeBeginPeriod(1)
        return lambda: winmm.timeEndPeriod(1)
    except Exception as exc:  # no es critico
        print(f"No se pudo subir la prioridad del proceso: {exc}")
        return lambda: None


class Camera(threading.Thread):
    """Captura en un hilo aparte y deja siempre el ULTIMO cuadro, ya reducido y en RGB."""

    def __init__(self, args):
        super().__init__(daemon=True)
        self.args = args
        self.cap = self._open()
        self.cond = threading.Condition()
        self.rgb, self.stamp, self.running = None, 0, True
        self.dw = args.detect_width
        w = self.cap.get(cv2.CAP_PROP_FRAME_WIDTH) or 640
        h = self.cap.get(cv2.CAP_PROP_FRAME_HEIGHT) or 480
        self.dh = max(1, int(self.dw * h / w))

    def _open(self):
        a = self.args
        # CAP_DSHOW abre mucho mas rapido en Windows
        cap = cv2.VideoCapture(a.camera, cv2.CAP_DSHOW if sys.platform == "win32" else cv2.CAP_ANY)
        if not a.no_mjpg:
            cap.set(cv2.CAP_PROP_FOURCC, cv2.VideoWriter_fourcc(*"MJPG"))  # antes que width/height
        cap.set(cv2.CAP_PROP_FRAME_WIDTH, a.width)
        cap.set(cv2.CAP_PROP_FRAME_HEIGHT, a.height)
        cap.set(cv2.CAP_PROP_FPS, 30)
        cap.set(cv2.CAP_PROP_BUFFERSIZE, 1)  # menos retraso acumulado
        if a.exposure is not None:
            cap.set(cv2.CAP_PROP_AUTO_EXPOSURE, 0.25)  # 0.25 = manual en DirectShow (0.75 = automatica)
            cap.set(cv2.CAP_PROP_EXPOSURE, a.exposure)
        return cap

    def run(self):
        n = fails = 0
        while self.running:
            if not self.cap.grab():  # grab() solo toma el cuadro; decodificar (retrieve) es lo caro
                fails += 1
                if fails >= 30:
                    print("La camara dejo de responder: reabriendo...")
                    self.cap.release()
                    time.sleep(0.5)
                    self.cap, fails = self._open(), 0
                time.sleep(0.02)
                continue
            fails = 0
            n += 1
            if n % self.args.every:
                continue  # cuadro descartado sin decodificar
            ok, frame = self.cap.retrieve()
            if not ok:
                continue
            if frame.shape[1] != self.dw:
                frame = cv2.resize(frame, (self.dw, self.dh), interpolation=cv2.INTER_AREA)
            rgb = cv2.cvtColor(frame, cv2.COLOR_BGR2RGB)
            with self.cond:
                self.rgb, self.stamp = rgb, self.stamp + 1
                self.cond.notify()

    def wait(self, last_stamp, timeout=0.5):
        """Duerme hasta que haya un cuadro distinto de last_stamp (o pasen timeout segundos)."""
        with self.cond:
            self.cond.wait_for(lambda: self.stamp != last_stamp, timeout)
            return self.rgb, self.stamp


def draw_preview(view, joints):
    """view ya espejado; joints = lista de (x, y, vis) con x espejada, asi que coinciden."""
    h, w = view.shape[:2]
    pts = [(int(x * w), int(y * h), v) for x, y, v in joints]
    for a, b in BONES:
        if pts[a][2] > 0.4 and pts[b][2] > 0.4:
            cv2.line(view, pts[a][:2], pts[b][:2], (80, 220, 255), 2)
    for x, y, v in pts:
        cv2.circle(view, (x, y), 4, (0, 255, 0) if v > 0.4 else (0, 0, 255), -1)


def parse_args():
    ap = argparse.ArgumentParser(description="Pose por webcam -> OSC")
    ap.add_argument("--camera", type=int, default=0)
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--port", type=int, default=9000)
    ap.add_argument("--model", default="pose_landmarker_lite.task", help="archivo .task (se busca en la carpeta del proyecto)")
    ap.add_argument("--width", type=int, default=640)
    ap.add_argument("--height", type=int, default=480)
    ap.add_argument("--every", type=int, default=2, help="procesar 1 de cada N cuadros de la camara (30 fps / 2 = 15 Hz)")
    ap.add_argument("--detect-width", type=int, default=320, help="ancho al que se reduce el cuadro para detectar (menos = mas rapido, pero menos preciso)")
    ap.add_argument("--hold-last", type=float, default=0.6, help="segundos que se repite la ultima pose si se pierde a la persona")
    ap.add_argument("--exposure", type=float, default=None, help="exposicion manual (DirectShow, p. ej. -6); evita que la webcam baje los fps con poca luz")
    ap.add_argument("--no-mjpg", action="store_true", help="no pedir MJPG a la camara (si la imagen sale mal)")
    ap.add_argument("--no-preview", action="store_true")
    return ap.parse_args()


def main():
    args = parse_args()
    args.every = max(1, args.every)
    model = Path(args.model)
    if not model.is_absolute() and not model.exists():
        model = ROOT / model
    if not model.exists():
        sys.exit(f"No se encontro el modelo {args.model}. Debe estar en {ROOT} (pose_landmarker_lite.task).")

    options = vision.PoseLandmarkerOptions(
        base_options=mp_tasks.BaseOptions(model_asset_path=str(model)),
        running_mode=vision.RunningMode.VIDEO,  # con tracking: solo detecta de cero cuando pierde a la persona
        num_poses=1,
        min_pose_detection_confidence=0.4,  # un poco mas permisivo: pierde menos cuadros
        min_pose_presence_confidence=0.4,
        min_tracking_confidence=0.4,
    )

    restore_timer = boost_process()
    cv2.setNumThreads(1)  # dejar CPU a MediaPipe y a openFrameworks
    cam = Camera(args)
    if not cam.cap.isOpened():
        sys.exit(f"No se pudo abrir la camara {args.camera}. Probar con --camera 1.")
    if not args.no_preview:
        cv2.namedWindow(WINDOW, cv2.WINDOW_NORMAL)
        cv2.resizeWindow(WINDOW, 640, 480)  # el sistema agranda el cuadro chico: no cuesta CPU

    client = SimpleUDPClient(args.host, args.port)
    stamp, last_ts, last_beat, last_seen = 0, -1, 0.0, 0.0
    last_joints = None
    frames = detected = 0
    infer = gap_max = 0.0

    try:
        with vision.PoseLandmarker.create_from_options(options) as landmarker:
            # Calentamiento: la primera inferencia es lenta (reserva memoria, arma el grafo). Que sea ahora, no con alguien frente a la camara.
            blank = mp.Image(image_format=mp.ImageFormat.SRGB, data=np.zeros((cam.dh, cam.dw, 3), np.uint8))
            for _ in range(5):
                last_ts += 1
                landmarker.detect_for_video(blank, last_ts)

            cam.start()
            gc.collect()
            gc.freeze()  # lo ya creado no se vuelve a revisar...
            gc.disable()  # ...y el recolector no interrumpe el bucle (no hay ciclos de referencias: todo se libera por conteo)
            print(f"Enviando OSC a {args.host}:{args.port}. q o ESC en la ventana (o Ctrl+C) para salir.")
            t0 = t_report = prev = time.monotonic()

            while True:
                rgb, new_stamp = cam.wait(stamp)
                if new_stamp == stamp:  # todavia no hay cuadro nuevo
                    if not args.no_preview and cv2.waitKey(1) & 0xFF in (27, ord("q")):
                        break
                    continue
                stamp = new_stamp

                now = time.monotonic()
                gap_max = max(gap_max, now - prev)
                prev = now
                last_ts = max(int((now - t0) * 1000), last_ts + 1)  # MediaPipe exige timestamps crecientes
                result = landmarker.detect_for_video(mp.Image(image_format=mp.ImageFormat.SRGB, data=rgb), last_ts)
                infer += time.monotonic() - now

                joints = None
                if result.pose_landmarks:
                    lm = result.pose_landmarks[0]
                    joints = [(1.0 - lm[i].x, lm[i].y, lm[i].visibility or 0.0) for i in JOINTS]  # x espejada
                    last_joints, last_seen = joints, now
                    detected += 1
                elif last_joints and now - last_seen <= args.hold_last:
                    joints = last_joints  # se perdio un instante: repetir la ultima pose
                else:
                    last_joints = None

                if joints:
                    client.send_message("/pose/joints", [v for j in joints for v in j])
                elif now - last_beat >= 0.25:  # latido: Python vivo, sin nadie en cuadro
                    client.send_message("/pose/present", 0.0)
                    last_beat = now

                frames += 1
                if now - t_report >= 5.0:
                    print(
                        f"{frames / (now - t_report):.1f} fps | inferencia {1000 * infer / frames:.0f} ms"
                        f" | con persona {100 * detected // frames}% | peor pausa {1000 * gap_max:.0f} ms"
                    )
                    t_report, frames, detected, infer, gap_max = now, 0, 0, 0.0, 0.0
                    gc.collect()  # barato tras el freeze

                if not args.no_preview:
                    view = cv2.flip(cv2.cvtColor(rgb, cv2.COLOR_RGB2BGR), 1)  # espejo, sobre el cuadro chico
                    if joints:
                        draw_preview(view, joints)
                    cv2.imshow(WINDOW, view)
                    if cv2.waitKey(1) & 0xFF in (27, ord("q")):
                        break
    except KeyboardInterrupt:
        pass
    finally:
        cam.running = False
        cv2.destroyAllWindows()
        restore_timer()


if __name__ == "__main__":
    main()
