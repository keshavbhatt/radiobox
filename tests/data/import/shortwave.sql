-- Shortwave's library (data/database/migrations, schema.rs): uuid, is_local, data JSON, favicon.
CREATE TABLE library (uuid TEXT PRIMARY KEY NOT NULL, is_local BOOLEAN NOT NULL DEFAULT FALSE, data TEXT, favicon BLOB);
INSERT INTO library VALUES ('9c62a188-6155-486c-adb9-6b1744b32cc0', 0, '{"changeuuid":"x","stationuuid":"9c62a188-6155-486c-adb9-6b1744b32cc0","name":"Radio Zindagi","url":"https://zindagi.example/live.pls","url_resolved":"https://zindagi.example/live","homepage":"","favicon":"","tags":"hindi","country":"India","countrycode":"IN","language":"hindi","codec":"MP3","bitrate":128}', NULL);
INSERT INTO library VALUES ('5f8e3a10-0000-4000-8000-0000000000aa', 1, '{"name":"My Own Stream","url":"https://own.example/stream","url_resolved":"","codec":"","bitrate":0}', NULL);
INSERT INTO library VALUES ('ab12cd34-0000-4000-8000-0000000000bb', 0, NULL, NULL);
