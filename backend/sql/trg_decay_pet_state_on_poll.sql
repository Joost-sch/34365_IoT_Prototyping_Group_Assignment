-- companion uplink -> state down after 20 min
create or replace function public.decay_pet_state_on_poll()
returns trigger
language plpgsql
security definer
set search_path = ''
as $$
declare
    v_old         int;
    v_last_change timestamptz;
begin
    begin
        -- choose the companion
        if new.payload -> 'end_device_ids' ->> 'device_id' is distinct from 'character-device' then
            return new;
        end if;

        v_old := public.current_pet_state();
        -- if already sad
        if v_old <= 0 then
            return new;
        end if;

        -- drank in the last 20 min
        if exists (select 1 from public.water_logs where time_drank >= now() - interval '20 minutes') then
            return new;
        end if;

        -- max one step per 20 min
        select created_at into v_last_change from public.downlink_queue order by id desc limit 1;
        if v_last_change is not null and v_last_change > now() - interval '20 minutes' then
            return new;
        end if;

        insert into public.downlink_queue (pet_state) values (v_old - 1);
    exception when others then
        raise warning 'decay_pet_state_on_poll failed for uplinks.id %: % (%)',
            new.id, sqlerrm, sqlstate;
    end;
    return new;
end;
$$;

drop trigger if exists trg_decay_pet_state_on_poll on public.uplinks;
create trigger trg_decay_pet_state_on_poll
    after insert on public.uplinks
    for each row execute function public.decay_pet_state_on_poll();
