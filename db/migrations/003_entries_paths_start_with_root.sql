BEGIN;

DO $$
BEGIN
    IF NOT EXISTS (
        SELECT 1
        FROM pg_constraint
        WHERE conname = 'entries_path_starts_with_root'
          AND conrelid = 'entries'::regclass
    ) THEN
        ALTER TABLE entries
            ADD CONSTRAINT entries_path_starts_with_root
            CHECK (path LIKE 'root/%');
    END IF;
END
$$;

COMMIT;
