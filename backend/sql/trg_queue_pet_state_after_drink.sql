-- new drink -> state up
create or replace function public.queue_pet_state_after_drink()
returns trigger
language plpgsql
security definer
set search_path = ''
as $$
declare
    v_old  int;
    v_new  int;
    v_goal boolean;
begin
    begin
        v_old := public.current_pet_state();

        -- 95 % of today's goal reached?
        select exists (
            select 1
              from public.daily_water_progress
             where device_id = new.device_id
               and log_date = (now() at time zone 'utc')::date
               and percentage_reached >= 95
        ) into v_goal;

        -- goal -> excited, else one step up (max happy)
        if v_goal then
            v_new := 3;
        else
            v_new := least(v_old + 1, 2);
        end if;

        -- queue only if it changed
        if v_new <> v_old then
            insert into public.downlink_queue (pet_state) values (v_new);
        end if;
    exception when others then
        raise warning 'queue_pet_state_after_drink failed for water_logs.id %: % (%)',
            new.id, sqlerrm, sqlstate;
    end;
    return new;
end;
$$;

drop trigger if exists trg_queue_pet_state_after_drink on public.water_logs;
create trigger trg_queue_pet_state_after_drink
    after insert on public.water_logs
    for each row execute function public.queue_pet_state_after_drink();
