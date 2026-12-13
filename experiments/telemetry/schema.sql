-- Synthetic lab only. No account IDs, migrations or routes.
CREATE TABLE IF NOT EXISTS room_history (
  id INTEGER PRIMARY KEY,
  boot TEXT NOT NULL CHECK(length(boot)=32),
  seq INTEGER NOT NULL CHECK(seq BETWEEN 1 AND 9007199254740991),
  received_ms INTEGER NOT NULL,
  payload TEXT NOT NULL CHECK(length(CAST(payload AS BLOB)) BETWEEN 1 AND 1024),
  UNIQUE(boot,seq)
);
CREATE TRIGGER IF NOT EXISTS room_history_cap AFTER INSERT ON room_history
BEGIN
  DELETE FROM room_history WHERE id<=NEW.id-10080;
END;
