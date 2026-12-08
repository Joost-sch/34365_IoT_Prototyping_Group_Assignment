-- reset button in the dashboard
create or replace function public.demo_reset(p_device_id text)
returns int
language plpgsql
security definer
set search_path = ''
as $$
declare
    v_deleted int;
begin
    -- dashboard account only
    if (auth.jwt() ->> 'email') is distinct from 'dewdrop@gmail.com' then
        raise exception 'demo_reset: not allowed';
    end if;

    -- delete today's drinks
    delete from public.water_logs
     where device_id = p_device_id
       and time_drank >= date_trunc('day', now() at time zone 'Europe/Copenhagen') at time zone 'Europe/Copenhagen';
    get diagnostics v_deleted = row_count;

    -- companion back to sad
    insert into public.downlink_queue (pet_state) values (0);

    return v_deleted;
end;
$$;

revoke all on function public.demo_reset(text) from public, anon;
grant execute on function public.demo_reset(text) to authenticated;

-- dashboard can read the queue
create policy dewdrop_admin_downlink_queue_select
  on public.downlink_queue for select to authenticated
  using ((auth.jwt() ->> 'email') = 'dewdrop@gmail.com');
