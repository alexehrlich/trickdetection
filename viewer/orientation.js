// Turns the raw IMU stream into an orientation. No dependencies, so it also runs in node.
// Quaternions are [w, x, y, z]. The world frame is z-up.
(function (root) {
    const DEG = Math.PI / 180;

    const mul = (a, b) => [
        a[0] * b[0] - a[1] * b[1] - a[2] * b[2] - a[3] * b[3],
        a[0] * b[1] + a[1] * b[0] + a[2] * b[3] - a[3] * b[2],
        a[0] * b[2] - a[1] * b[3] + a[2] * b[0] + a[3] * b[1],
        a[0] * b[3] + a[1] * b[2] - a[2] * b[1] + a[3] * b[0],
    ];
    const conj = (q) => [q[0], -q[1], -q[2], -q[3]];
    const normalize = (v) => {
        const n = Math.hypot(...v);
        return v.map((x) => x / n);
    };
    const rotate = (q, v) => mul(mul(q, [0, ...v]), conj(q)).slice(1);
    const aroundZ = (rad) => [Math.cos(rad / 2), 0, 0, Math.sin(rad / 2)];

    const UP = [0, 0, 1];

    // Shortest rotation that takes unit vector a to unit vector b
    function between(a, b) {
        const d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
        if (d < -0.99999) {
            // Opposite vectors: any perpendicular axis works
            const axis = Math.abs(a[0]) < 0.9 ? [0, -a[2], a[1]] : [a[2], 0, -a[0]];
            return [0, ...normalize(axis)];
        }
        return normalize([
            1 + d,
            a[1] * b[2] - a[2] * b[1],
            a[2] * b[0] - a[0] * b[2],
            a[0] * b[1] - a[1] * b[0],
        ]);
    }

    // "L,ts,ax,ay,az,gx,gy,gz" -> sample, or null for every other line.
    // The Arduino library reports x = -rawY, y = -rawX on the Nano 33 BLE. That is a mirrored
    // (left-handed) frame, where gyro and accelerometer contradict each other. Undo it here.
    function parseLine(line) {
        if (!line.startsWith("L,")) return null;
        const f = line.trim().split(",").slice(1);
        if (f.length !== 7 || f.some((s) => s === "")) return null;
        const v = f.map(Number);
        if (!v.every(Number.isFinite)) return null;
        return { ts: v[0], acc: [-v[2], -v[1], v[3]], gyr: [-v[5], -v[4], v[6]] };
    }

    const KP = 1.0;            // how fast the accelerometer corrects the tilt (1/s)
    const ACC_TOLERANCE = 0.15; // only trust the accelerometer within 1 g +- this
    const MAX_GAP_MS = 500;
    const STILL_GYRO = 3;      // deg/s
    const STILL_ACC = 0.03;    // g
    const STILL_MS = 500;
    const BIAS_RATE = 1.0;     // how fast the gyro offset is learned while still (1/s)

    // Mahony-style filter: integrate the gyro, pull the tilt towards gravity
    class OrientationFilter {
        constructor() {
            this.q = [1, 0, 0, 0]; // sensor -> world
            this.bias = [0, 0, 0]; // deg/s
            this.last = null;
        }

        update(s) {
            const g = Math.hypot(...s.acc);
            const dtMs = this.last ? s.ts - this.last.ts : NaN;

            if (!(dtMs >= 0 && dtMs <= MAX_GAP_MS)) {
                // First sample, reboot or long gap: take the tilt from gravity, keep the heading
                if (g > 0.5) this._snapToGravity(s.acc.map((x) => x / g));
                this._restartStill(s);
                this.last = s;
                return;
            }

            const dt = dtMs / 1000;
            this._learnBias(s, dt);

            // Mean of both samples (trapezoid) is more accurate during fast rotations
            const w = s.gyr.map((x, i) => ((x + this.last.gyr[i]) / 2 - this.bias[i]) * DEG);

            if (Math.abs(g - 1) < ACC_TOLERANCE) {
                const a = s.acc.map((x) => x / g);
                const u = rotate(conj(this.q), UP);
                w[0] += KP * (a[1] * u[2] - a[2] * u[1]);
                w[1] += KP * (a[2] * u[0] - a[0] * u[2]);
                w[2] += KP * (a[0] * u[1] - a[1] * u[0]);
            }

            const speed = Math.hypot(...w);
            if (speed > 1e-9) {
                const half = (speed * dt) / 2;
                const k = Math.sin(half) / speed;
                this.q = normalize(mul(this.q, [Math.cos(half), w[0] * k, w[1] * k, w[2] * k]));
            }
            this.last = s;
        }

        _snapToGravity(up) {
            this.q = normalize(mul(between(rotate(this.q, up), UP), this.q));
        }

        _restartStill(s) {
            this.stillSince = s.ts;
            this.stillAcc = s.acc;
        }

        _learnBias(s, dt) {
            const moving =
                Math.hypot(...s.gyr) > STILL_GYRO ||
                Math.hypot(...s.acc.map((x, i) => x - this.stillAcc[i])) > STILL_ACC;
            if (moving) return this._restartStill(s);
            if (s.ts - this.stillSince < STILL_MS) return;
            const k = Math.min(1, BIAS_RATE * dt);
            this.bias = this.bias.map((b, i) => b + (s.gyr[i] - b) * k);
        }
    }

    // How the sensor sits on the board. Board frame: x = nose, y = left, z = up (grip side).
    class Mount {
        constructor(up = UP, steps = 0) {
            this.up = up;       // the board's up direction in the sensor frame
            this.steps = steps; // nose direction in quarter turns around z
            this.heading = [1, 0, 0, 0];
        }

        _sensorToBoard() {
            return mul(aroundZ((this.steps * Math.PI) / 2), between(this.up, UP));
        }

        // The board lies flat with the nose pointing at the screen
        level(q) {
            this.up = normalize(rotate(conj(q), UP));
            this.resetHeading(q);
        }

        resetHeading(q) {
            const b = mul(q, conj(this._sensorToBoard()));
            this.heading = aroundZ(-2 * Math.atan2(b[3], b[0]));
        }

        turnNose(q) {
            this.steps = (this.steps + 1) % 4;
            this.resetHeading(q);
        }

        boardQuaternion(q) {
            return mul(this.heading, mul(q, conj(this._sensorToBoard())));
        }
    }

    const api = { mul, conj, normalize, rotate, between, aroundZ, parseLine, OrientationFilter, Mount };
    if (typeof module !== "undefined") module.exports = api;
    else root.Orientation = api;
})(this);
