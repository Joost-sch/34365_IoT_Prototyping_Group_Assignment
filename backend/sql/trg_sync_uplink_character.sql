-- companion uplink -> character_logs
create or replace function public.sync_uplink_to_character()
returns trigger
language plpgsql
security definer
set search_path = ''
as $$
declare
    v_device_id     text;
    v_pet_state     smallint;
    v_time_received timestamptz;
    v_pet_mood      text;
begin
    begin
        -- only companion uplinks (port 2)
        if (new.payload -> 'uplink_message' ->> 'f_port')::int is distinct from 2 then
            return new;
        end if;

        v_device_id := new.payload -> 'end_device_ids' ->> 'device_id';

        -- first byte = face shown
        v_pet_state := get_byte(decode(new.payload -> 'uplink_message' ->> 'frm_payload', 'base64'), 0);
        v_pet_mood := case v_pet_state
            when 0 then 'sad'
            when 1 then 'neutral'
            when 2 then 'happy'
            end;

        v_time_received := coalesce((new.payload ->> 'received_at')::timestamptz, now());

        if v_device_id is not null and v_pet_state is not null then
            insert into public.character_logs (device_id, pet_state, time_received, pet_mood)
            values (v_device_id, v_pet_state, v_time_received, v_pet_mood);
        end if;
    exception when others then
        raise warning 'sync_uplink_to_character failed for uplinks.id %: % (%)',
            new.id, sqlerrm, sqlstate;
    end;
    return new;
end;
$$;

drop trigger if exists trg_sync_uplink_character on public.uplinks;
create trigger trg_sync_uplink_character
    after insert on public.uplinks
    for each row execute function public.sync_uplink_to_character();
