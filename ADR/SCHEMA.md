# Схема базы данных (версия 2)

Источник правды для модели: ADR-0004. Хранение: ADR-0005. Журнал: ADR-0011.
Соглашения: даты `YYYY-MM-DD` (TEXT), время `HH:MM` (TEXT), моменты UTC ISO-8601 с миллисекундами (TEXT), цвет = индекс северной палитры 0-15 (INTEGER, -1 = нет / по проекту), булевы INTEGER 0/1, порядок REAL. Мягкое удаление через `deleted_at`, физическое удаление (очистка корзины) каскадом.

```sql
PRAGMA user_version = 1;

-- Люди (общий справочник)
CREATE TABLE person (
  id          INTEGER PRIMARY KEY,
  uuid        BLOB    NOT NULL UNIQUE,
  name        TEXT    NOT NULL,
  initials    TEXT    NOT NULL DEFAULT '',
  title       TEXT    NOT NULL DEFAULT '',
  contacts    TEXT    NOT NULL DEFAULT '',
  note        TEXT    NOT NULL DEFAULT '',
  color       INTEGER NOT NULL DEFAULT 0,
  is_me       INTEGER NOT NULL DEFAULT 0,
  archived    INTEGER NOT NULL DEFAULT 0,
  created_at  TEXT    NOT NULL,
  updated_at  TEXT    NOT NULL
);
CREATE UNIQUE INDEX person_me ON person(is_me) WHERE is_me = 1;

-- Проекты
CREATE TABLE project (
  id          INTEGER PRIMARY KEY,
  uuid        BLOB    NOT NULL UNIQUE,
  name        TEXT    NOT NULL,
  key         TEXT    NOT NULL DEFAULT '',
  description TEXT    NOT NULL DEFAULT '',
  color       INTEGER NOT NULL DEFAULT 0,
  icon        INTEGER NOT NULL DEFAULT 0,
  status      INTEGER NOT NULL DEFAULT 0,      -- 0 активный, 1 пауза, 2 завершён, 3 архив
  is_personal INTEGER NOT NULL DEFAULT 0,      -- пометка "Личное"
  start_date  TEXT,
  target_date TEXT,
  owner_id    INTEGER REFERENCES person(id) ON DELETE SET NULL,
  map_x       REAL,                            -- положение на карте связей, NULL = авто
  map_y       REAL,
  sort        REAL    NOT NULL DEFAULT 0,
  created_at  TEXT    NOT NULL,
  updated_at  TEXT    NOT NULL,
  deleted_at  TEXT
);

CREATE TABLE project_member (
  project_id  INTEGER NOT NULL REFERENCES project(id) ON DELETE CASCADE,
  person_id   INTEGER NOT NULL REFERENCES person(id)  ON DELETE CASCADE,
  role        TEXT    NOT NULL DEFAULT '',
  added_at    TEXT    NOT NULL,
  PRIMARY KEY (project_id, person_id)
) WITHOUT ROWID;

-- Связки проектов
CREATE TABLE connection (
  id          INTEGER PRIMARY KEY,
  uuid        BLOB    NOT NULL UNIQUE,
  name        TEXT    NOT NULL,
  description TEXT    NOT NULL DEFAULT '',
  color       INTEGER NOT NULL DEFAULT 0,
  archived    INTEGER NOT NULL DEFAULT 0,
  created_at  TEXT    NOT NULL,
  updated_at  TEXT    NOT NULL,
  deleted_at  TEXT
);

CREATE TABLE connection_project (
  connection_id INTEGER NOT NULL REFERENCES connection(id) ON DELETE CASCADE,
  project_id    INTEGER NOT NULL REFERENCES project(id)    ON DELETE CASCADE,
  PRIMARY KEY (connection_id, project_id)
) WITHOUT ROWID;
CREATE INDEX connection_project_by_project ON connection_project(project_id);

-- Справочники
CREATE TABLE status (
  id          INTEGER PRIMARY KEY,
  uuid        BLOB    NOT NULL UNIQUE,
  name        TEXT    NOT NULL,
  color       INTEGER NOT NULL,
  category    INTEGER NOT NULL,                -- 0 todo, 1 active, 2 waiting, 3 review, 4 done, 5 cancelled
  sort        REAL    NOT NULL,
  is_default  INTEGER NOT NULL DEFAULT 0,
  archived    INTEGER NOT NULL DEFAULT 0
);
CREATE UNIQUE INDEX status_default ON status(is_default) WHERE is_default = 1;

CREATE TABLE tag (
  id          INTEGER PRIMARY KEY,
  uuid        BLOB    NOT NULL UNIQUE,
  name        TEXT    NOT NULL,
  color       INTEGER NOT NULL DEFAULT 0,
  importance  INTEGER NOT NULL DEFAULT 0,      -- 0 без важности, 1 низкая, 3 высокая, 4 критичная
  sort        REAL    NOT NULL DEFAULT 0,
  archived    INTEGER NOT NULL DEFAULT 0,
  CHECK (importance IN (0, 1, 3, 4))
);

-- Стратегический план (проекта или связки)
CREATE TABLE plan_item (
  id            INTEGER PRIMARY KEY,
  uuid          BLOB    NOT NULL UNIQUE,
  project_id    INTEGER REFERENCES project(id)    ON DELETE CASCADE,
  connection_id INTEGER REFERENCES connection(id) ON DELETE CASCADE,
  parent_id     INTEGER REFERENCES plan_item(id)  ON DELETE CASCADE,
  title         TEXT    NOT NULL,
  body          TEXT    NOT NULL DEFAULT '',
  status        INTEGER NOT NULL DEFAULT 0,      -- 0 идея, 1 запланировано, 2 в работе, 3 сделано, 4 отказались
  horizon       INTEGER NOT NULL DEFAULT 0,      -- 0 без срока, 1 месяц, 2 квартал, 3 год, 4 когда-нибудь
  target_date   TEXT,
  sort          REAL    NOT NULL DEFAULT 0,
  created_at    TEXT    NOT NULL,
  updated_at    TEXT    NOT NULL,
  deleted_at    TEXT,
  CHECK ((project_id IS NULL) <> (connection_id IS NULL))
);
CREATE INDEX plan_by_project    ON plan_item(project_id, sort)    WHERE project_id IS NOT NULL;
CREATE INDEX plan_by_connection ON plan_item(connection_id, sort) WHERE connection_id IS NOT NULL;

-- Повторы (ADR-0020)
CREATE TABLE recurrence (
  id          INTEGER PRIMARY KEY,
  uuid        BLOB    NOT NULL UNIQUE,
  rule        TEXT    NOT NULL,                -- JSON: {"freq":"week","n":1,"days":[1,4],"until":null,"count":null}
  template    TEXT    NOT NULL,                -- JSON: поля шаблона задачи
  start_date  TEXT    NOT NULL,
  generated_until TEXT,
  created_at  TEXT    NOT NULL,
  updated_at  TEXT    NOT NULL,
  deleted_at  TEXT
);

-- Задачи
CREATE TABLE task (
  id            INTEGER PRIMARY KEY,
  uuid          BLOB    NOT NULL UNIQUE,
  project_id    INTEGER REFERENCES project(id)    ON DELETE CASCADE,
  title         TEXT    NOT NULL,
  description   TEXT    NOT NULL DEFAULT '',
  status_id     INTEGER NOT NULL REFERENCES status(id),
  effort        INTEGER NOT NULL DEFAULT 0,      -- 0 не указана .. 4 очень сложная
  start_date    TEXT,
  due_date      TEXT,
  due_time      TEXT,
  is_milestone  INTEGER NOT NULL DEFAULT 0,
  waiting_for   TEXT    NOT NULL DEFAULT '',
  plan_item_id  INTEGER REFERENCES plan_item(id)  ON DELETE SET NULL,
  recurrence_id INTEGER REFERENCES recurrence(id) ON DELETE SET NULL,
  sort          REAL    NOT NULL DEFAULT 0,
  completed_at  TEXT,
  created_at    TEXT    NOT NULL,
  updated_at    TEXT    NOT NULL,
  deleted_at    TEXT,
  CHECK (start_date IS NULL OR (due_date IS NOT NULL AND start_date <= due_date)),
  CHECK (due_time IS NULL OR due_date IS NOT NULL)
);
CREATE INDEX task_due     ON task(deleted_at, due_date);
CREATE INDEX task_project ON task(project_id, deleted_at);
CREATE INDEX task_start   ON task(start_date) WHERE start_date IS NOT NULL;
CREATE INDEX task_plan    ON task(plan_item_id) WHERE plan_item_id IS NOT NULL;

CREATE TABLE task_person (
  task_id     INTEGER NOT NULL REFERENCES task(id)   ON DELETE CASCADE,
  person_id   INTEGER NOT NULL REFERENCES person(id) ON DELETE CASCADE,
  role        INTEGER NOT NULL,                -- 0 ответственный, 1 исполнитель, 2 согласующий, 3 наблюдатель
  assignment  TEXT    NOT NULL DEFAULT '',     -- "что должен сделать"
  sort        REAL    NOT NULL DEFAULT 0,
  PRIMARY KEY (task_id, person_id, role)
) WITHOUT ROWID;
CREATE UNIQUE INDEX task_one_responsible ON task_person(task_id) WHERE role = 0;
CREATE INDEX task_person_by_person ON task_person(person_id, role);

CREATE TABLE checklist_item (
  id          INTEGER PRIMARY KEY,
  task_id     INTEGER NOT NULL REFERENCES task(id)   ON DELETE CASCADE,
  title       TEXT    NOT NULL,
  done        INTEGER NOT NULL DEFAULT 0,
  person_id   INTEGER REFERENCES person(id) ON DELETE SET NULL,
  due_date    TEXT,
  sort        REAL    NOT NULL DEFAULT 0,
  done_at     TEXT,
  created_at  TEXT    NOT NULL
);
CREATE INDEX checklist_by_task ON checklist_item(task_id, sort);

CREATE TABLE task_tag (
  task_id     INTEGER NOT NULL REFERENCES task(id) ON DELETE CASCADE,
  tag_id      INTEGER NOT NULL REFERENCES tag(id)  ON DELETE CASCADE,
  PRIMARY KEY (task_id, tag_id)
) WITHOUT ROWID;
CREATE INDEX task_tag_by_tag ON task_tag(tag_id);

CREATE TABLE approval (
  id          INTEGER PRIMARY KEY,
  uuid        BLOB    NOT NULL UNIQUE,
  task_id     INTEGER NOT NULL REFERENCES task(id) ON DELETE CASCADE,
  person_id   INTEGER REFERENCES person(id) ON DELETE SET NULL,
  decision    INTEGER NOT NULL,                -- 0 одобрено, 1 вернуть на доработку
  comment     TEXT    NOT NULL DEFAULT '',
  created_at  TEXT    NOT NULL
);
CREATE INDEX approval_by_task ON approval(task_id, created_at);

-- Заметки
CREATE TABLE note (
  id          INTEGER PRIMARY KEY,
  uuid        BLOB    NOT NULL UNIQUE,
  title       TEXT    NOT NULL DEFAULT '',
  body        TEXT    NOT NULL DEFAULT '',
  color       INTEGER NOT NULL DEFAULT -1,     -- -1 цвет проекта или без цвета
  task_id     INTEGER REFERENCES task(id)    ON DELETE CASCADE,
  project_id  INTEGER REFERENCES project(id) ON DELETE CASCADE,
  note_date   TEXT,
  pinned      INTEGER NOT NULL DEFAULT 0,
  grid_w      INTEGER NOT NULL DEFAULT 1 CHECK (grid_w BETWEEN 1 AND 4),
  grid_h      INTEGER NOT NULL DEFAULT 2 CHECK (grid_h BETWEEN 1 AND 6),
  grid_order  REAL    NOT NULL DEFAULT 0,
  created_at  TEXT    NOT NULL,
  updated_at  TEXT    NOT NULL,
  deleted_at  TEXT
);
CREATE INDEX note_task    ON note(task_id)    WHERE task_id IS NOT NULL;
CREATE INDEX note_project ON note(project_id) WHERE project_id IS NOT NULL;
CREATE INDEX note_by_date ON note(note_date)  WHERE note_date IS NOT NULL;
CREATE INDEX note_order   ON note(deleted_at, pinned, grid_order);

CREATE TABLE note_person (
  note_id     INTEGER NOT NULL REFERENCES note(id)   ON DELETE CASCADE,
  person_id   INTEGER NOT NULL REFERENCES person(id) ON DELETE CASCADE,
  PRIMARY KEY (note_id, person_id)
) WITHOUT ROWID;
CREATE INDEX note_person_by_person ON note_person(person_id);

CREATE TABLE note_tag (
  note_id     INTEGER NOT NULL REFERENCES note(id) ON DELETE CASCADE,
  tag_id      INTEGER NOT NULL REFERENCES tag(id)  ON DELETE CASCADE,
  PRIMARY KEY (note_id, tag_id)
) WITHOUT ROWID;

-- Журнал (без внешних ключей: переживает удаление сущностей)
CREATE TABLE activity (
  id               INTEGER PRIMARY KEY,
  ts               TEXT    NOT NULL,           -- UTC
  local_date       TEXT    NOT NULL,           -- локальная дата события
  project_id       INTEGER,
  connection_id    INTEGER,
  entity           INTEGER NOT NULL,           -- 0 задача, 1 проект, 2 пункт плана, 3 заметка, 4 связка, 5 человек, 6 настройки
  entity_id        INTEGER NOT NULL,
  entity_uuid      BLOB    NOT NULL,
  entity_title     TEXT    NOT NULL,           -- снимок названия
  action           INTEGER NOT NULL,           -- код события, список в src/core/model.h
  actor_id         INTEGER,
  actor_name       TEXT    NOT NULL,           -- снимок
  responsible_name TEXT    NOT NULL DEFAULT '',-- снимок ответственного задачи
  executors        TEXT    NOT NULL DEFAULT '',-- снимок исполнителей через запятую
  changes          TEXT    NOT NULL DEFAULT '[]', -- JSON [{"f":"status","o":"В работе","n":"На согласовании"}]
  comment          TEXT    NOT NULL DEFAULT '',
  coalesce_key     TEXT                        -- серия склеиваемых правок текста
);
CREATE INDEX activity_project ON activity(project_id, ts);
CREATE INDEX activity_entity  ON activity(entity, entity_id, ts);
CREATE INDEX activity_date    ON activity(local_date);
CREATE INDEX activity_conn    ON activity(connection_id, ts) WHERE connection_id IS NOT NULL;

-- Виды и настройки
CREATE TABLE saved_view (
  id          INTEGER PRIMARY KEY,
  uuid        BLOB    NOT NULL UNIQUE,
  name        TEXT    NOT NULL,
  scope       INTEGER NOT NULL,                -- 0 главный экран, 1 задачи, 2 заметки
  payload     TEXT    NOT NULL,                -- JSON: фильтр, вид, группировка
  sort        REAL    NOT NULL DEFAULT 0
);

CREATE TABLE setting (
  key         TEXT PRIMARY KEY,
  value       TEXT NOT NULL
) WITHOUT ROWID;

-- Поиск
CREATE VIRTUAL TABLE search USING fts5(
  kind UNINDEXED,                               -- task, project, note, plan, person, connection
  ref  UNINDEXED,                               -- id сущности
  title, body,
  tokenize = 'unicode61 remove_diacritics 2'
);
```

## Версия 2: личный дневник (ADR-0021)
Добавляется миграцией поверх версии 1, таблицы версии 1 не меняются. Новая рабочая область создаётся сразу со схемой 2.
```sql
PRAGMA user_version = 2;

CREATE TABLE IF NOT EXISTS diary_entry (
  id          INTEGER PRIMARY KEY,
  uuid        BLOB    NOT NULL UNIQUE,
  entry_date  TEXT    NOT NULL,                 -- дата, к которой относится запись
  title       TEXT    NOT NULL DEFAULT '',
  body        TEXT    NOT NULL DEFAULT '',      -- Markdown-lite
  mood        INTEGER NOT NULL DEFAULT 0 CHECK (mood BETWEEN 0 AND 5),   -- 0 не указано, 1 тяжело ... 5 отлично
  favorite    INTEGER NOT NULL DEFAULT 0,
  created_at  TEXT    NOT NULL,                 -- момент написания (UTC)
  updated_at  TEXT    NOT NULL,
  deleted_at  TEXT
);
CREATE INDEX IF NOT EXISTS diary_by_date ON diary_entry(entry_date) WHERE deleted_at IS NULL;
```
Связей с другими таблицами нет, строк в `activity` и `search` дневник не создаёт.

## local.db (незашифрованная, на конкретном компьютере)
```sql
CREATE TABLE kv (key TEXT PRIMARY KEY, value BLOB NOT NULL) WITHOUT ROWID;
-- ключи: wrap.mode (dpapi|pin), wrap.blob, wrap.salt, wrap.kdf, pin.fails, pin.lock_until,
--        window.placement, data.path, last_backup_at
```

## Начальные данные при создании рабочей области
- `person`: владелец (`is_me = 1`, имя из первого запуска).
- `status`: шесть статусов по умолчанию на языке интерфейса (ADR-0004), "Запланировано" с `is_default = 1`.
- `tag`: "Критично" (importance 4), "Важно" (3), "Не срочно" (1).
- Важность задачи в запросах: `COALESCE((SELECT MAX(t.importance) FROM task_tag tt JOIN tag t ON t.id = tt.tag_id WHERE tt.task_id = task.id AND t.importance > 0), 2)`.
- `setting`: пусто (действуют значения по умолчанию из кода, ADR-0013).
- Демо-проект с примерами, если выбран при первом запуске.
