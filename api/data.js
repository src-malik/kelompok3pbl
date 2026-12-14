import { neon } from "@neondatabase/serverless";

const JSON_HEADERS = {
  "Content-Type": "application/json; charset=utf-8",
  "Cache-Control": "no-store",
};

function reply(payload, status = 200) {
  return new Response(JSON.stringify(payload), {
    status,
    headers: JSON_HEADERS,
  });
}

function finiteNumber(value) {
  if (value === null || value === undefined || value === "") return null;
  const parsed = Number(value);
  return Number.isFinite(parsed) ? parsed : null;
}

function mapRow(row) {
  return {
    id: Number(row.id),
    device_id: row.device_id,
    seq: row.seq === null ? null : Number(row.seq),
    jarak_air_m: Number(row.jarak_air_m),
    tinggi_air_m: Number(row.tinggi_air_m),
    jarak_air_cm: Number(row.jarak_air_cm),
    tinggi_air_cm: Number(row.tinggi_air_cm),
    status: row.status,
    rssi: row.rssi === null ? null : Number(row.rssi),
    snr: row.snr === null ? null : Number(row.snr),
    timestamp: Math.floor(new Date(row.measured_at).getTime() / 1000),
  };
}

function getDatabase() {
  const connectionString = process.env.DATABASE_URL;
  if (!connectionString) throw new Error("Environment variable DATABASE_URL belum diatur.");
  return neon(connectionString);
}

export default {
  async fetch(request) {
    const url = new URL(request.url);

    if (url.pathname !== "/api/data") {
      return reply({ error: "Endpoint tidak ditemukan." }, 404);
    }

    if (request.method === "GET") {
      try {
        const sql = getDatabase();

        if (url.searchParams.get("health") === "1") {
          await sql`SELECT 1`;
          return reply({ status: "ok", database: "connected" });
        }

        const rawLimit = Number(url.searchParams.get("limit") || 20);
        const limit = Number.isFinite(rawLimit)
          ? Math.min(100, Math.max(1, Math.trunc(rawLimit)))
          : 20;

        const rows = await sql`
          SELECT id, device_id, seq, jarak_air_m, tinggi_air_m,
                 jarak_air_cm, tinggi_air_cm, status, rssi, snr,
                 measured_at
          FROM readings
          ORDER BY measured_at DESC, id DESC
          LIMIT ${limit}
        `;

        const history = rows.reverse().map(mapRow);
        const latest = history.length ? history[history.length - 1] : null;

        return reply({
          hasData: Boolean(latest),
          source: "vercel-neon",
          latest,
          history,
        });
      } catch (error) {
        console.error("GET /api/data error:", error);
        return reply({ error: "Gagal mengambil data dari database." }, 500);
      }
    }

    if (request.method === "POST") {
      const expectedKey = process.env.DEVICE_API_KEY;
      const suppliedKey = request.headers.get("x-device-key");

      if (!expectedKey) {
        return reply({ error: "DEVICE_API_KEY belum diatur di environment Vercel." }, 500);
      }
      if (!suppliedKey || suppliedKey !== expectedKey) {
        return reply({ error: "Kunci perangkat tidak valid." }, 401);
      }

      let body;
      try {
        body = await request.json();
      } catch {
        return reply({ error: "Body harus berupa JSON yang valid." }, 400);
      }

      const distanceM = finiteNumber(body.jarak_air_m ?? body.jarak_m)
        ?? (finiteNumber(body.jarak_air_cm) !== null ? finiteNumber(body.jarak_air_cm) / 100 : null);
      const heightM = finiteNumber(body.tinggi_air_m ?? body.tinggi_m)
        ?? (finiteNumber(body.tinggi_air_cm) !== null ? finiteNumber(body.tinggi_air_cm) / 100 : null);

      if (distanceM === null || heightM === null || distanceM < 0 || heightM < 0) {
        return reply({ error: "Nilai jarak dan tinggi air wajib berupa angka positif." }, 400);
      }

      const distanceCm = finiteNumber(body.jarak_air_cm) ?? distanceM * 100;
      const heightCm = finiteNumber(body.tinggi_air_cm) ?? heightM * 100;
      let status = String(body.status || "").trim().toUpperCase();
      if (!["AMAN", "WASPADA", "BAHAYA"].includes(status)) {
        status = heightM >= 1.5 ? "BAHAYA" : heightM >= 1.0 ? "WASPADA" : "AMAN";
      }

      const seqValue = finiteNumber(body.seq);
      const seq = seqValue !== null && Number.isInteger(seqValue) ? seqValue : null;
      const rssiValue = finiteNumber(body.rssi);
      const snrValue = finiteNumber(body.snr);
      const deviceId = String(body.device_id || "gateway-esp32-01").slice(0, 80);

      // Gunakan waktu dari Gateway bila NTP sudah tersinkronisasi; jika tidak, gunakan waktu server.
      const suppliedTimestamp = finiteNumber(body.timestamp);
      const nowSeconds = Math.floor(Date.now() / 1000);
      const measuredAt = suppliedTimestamp !== null && suppliedTimestamp >= 1700000000
        && suppliedTimestamp <= nowSeconds + 300
        ? new Date(suppliedTimestamp * 1000).toISOString()
        : new Date().toISOString();

      try {
        const sql = getDatabase();
        const inserted = await sql`
          INSERT INTO readings (
            device_id, seq, jarak_air_m, tinggi_air_m,
            jarak_air_cm, tinggi_air_cm, status, rssi, snr, measured_at
          ) VALUES (
            ${deviceId}, ${seq}, ${distanceM}, ${heightM},
            ${distanceCm}, ${heightCm}, ${status}, ${rssiValue}, ${snrValue}, ${measuredAt}
          )
          RETURNING id
        `;

        return reply({
          ok: true,
          message: "Data berhasil disimpan.",
          id: Number(inserted[0].id),
        }, 201);
      } catch (error) {
        console.error("POST /api/data error:", error);
        return reply({ error: "Gagal menyimpan data ke database." }, 500);
      }
    }

    return new Response(JSON.stringify({ error: "Method tidak didukung." }), {
      status: 405,
      headers: { ...JSON_HEADERS, Allow: "GET, POST" },
    });
  },
};
