-- Olivia's saved stations (src/store.cpp, store version 2 and later).
CREATE TABLE radio_favourite (channelId varchar(300) PRIMARY KEY, url varchar(900), title varchar(500), lang varchar(500), country varchar(800));
INSERT INTO radio_favourite VALUES ('87600', 'http://stream-uk1.radioparadise.example/aac-320', 'Radio Paradise (320k)', '(English)', 'United States of America');
INSERT INTO radio_favourite VALUES ('12', 'not a url', 'Broken', '', '');
