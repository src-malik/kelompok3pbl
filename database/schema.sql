-- Jalankan sekali di Neon SQL Editor.
CREATE TABLE IF NOT EXISTS readings (
  id BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
  device_id TEXT NOT NULL DEFAULT 'gateway-esp32-01',
  seq BIGINT,
  jarak_air_m DOUBLE PRECISION NOT NULL,
  tinggi_air_m DOUBLE PRECISION NOT NULL,
  jarak_air_cm DOUBLE PRECISION NOT NULL,
  tinggi_air_cm DOUBLE PRECISION NOT NULL,
  status TEXT NOT NULL CHECK (status IN ('AMAN', 'WASPADA', 'BAHAYA')),
  rssi INTEGER,
  snr DOUBLE PRECISION,
  measured_at TIMESTAMPTZ NOT NULL,
  created_at TIMESTAMPTZ NOT NULL DEFAULT NOW()
);

CREATE INDEX IF NOT EXISTS idx_readings_measured_at
  ON readings (measured_at DESC, id DESC);

CREATE INDEX IF NOT EXISTS idx_readings_device_measured_at
  ON readings (device_id, measured_at DESC);
