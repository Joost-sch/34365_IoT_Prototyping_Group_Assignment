-- Dewdrop app access migration.
-- Create the admin account in Supabase Auth separately; never store its password here.
-- This grants app access only to the authenticated admin email below.
-- The dashboard also reads the existing daily_water_progress view/table.
--
-- IoT ingestion must use the Supabase service_role (which bypasses RLS), or its
-- trigger functions must run with a privileged owner. If ingestion uses anon,
-- enabling RLS here will block its inserts into water_logs/character_logs.
-- Confirm that before applying this migration; the IoT triggers are not changed.

begin;

create index if not exists water_logs_device_time_drank_idx
  on public.water_logs (device_id, time_drank desc);

create index if not exists character_logs_device_time_received_idx
  on public.character_logs (device_id, time_received desc);

alter table public.user_profile enable row level security;
alter table public.water_logs enable row level security;
alter table public.character_logs enable row level security;

grant select, insert, update on public.user_profile to authenticated;
grant select on public.water_logs to authenticated;
grant select on public.character_logs to authenticated;
grant select on public.daily_water_progress to authenticated;

create policy dewdrop_admin_profile_select
  on public.user_profile
  for select
  to authenticated
  using ((auth.jwt() ->> 'email') = 'dewdrop@gmail.com');

create policy dewdrop_admin_profile_insert
  on public.user_profile
  for insert
  to authenticated
  with check ((auth.jwt() ->> 'email') = 'dewdrop@gmail.com');

create policy dewdrop_admin_profile_update
  on public.user_profile
  for update
  to authenticated
  using ((auth.jwt() ->> 'email') = 'dewdrop@gmail.com')
  with check ((auth.jwt() ->> 'email') = 'dewdrop@gmail.com');

create policy dewdrop_admin_water_logs_select
  on public.water_logs
  for select
  to authenticated
  using ((auth.jwt() ->> 'email') = 'dewdrop@gmail.com');

create policy dewdrop_admin_character_logs_select
  on public.character_logs
  for select
  to authenticated
  using ((auth.jwt() ->> 'email') = 'dewdrop@gmail.com');

-- 1 Dec: the face comes from the newest downlink_queue row (what the backend sent to the companion)
grant select on public.downlink_queue to authenticated;

create policy dewdrop_admin_downlink_queue_select
  on public.downlink_queue
  for select
  to authenticated
  using ((auth.jwt() ->> 'email') = 'dewdrop@gmail.com');


-- 1 Dec: Reset demo button (clears today's drinks for one bottle, face to sad)
create or replace function public.demo_reset(p_device_id text)
returns int
language plpgsql
security definer
set search_path = ''
as $$
declare
    v_deleted int;
begin
    if (auth.jwt() ->> 'email') is distinct from 'dewdrop@gmail.com' then
        raise exception 'demo_reset: not allowed';
    end if;

    delete from public.water_logs
     where device_id = p_device_id
       and time_drank >= date_trunc('day', now() at time zone 'Europe/Copenhagen') at time zone 'Europe/Copenhagen';
    get diagnostics v_deleted = row_count;

    -- Face to sad; the downlink_queue trigger sends it to the companion
    insert into public.downlink_queue (pet_state) values (0);

    return v_deleted;
end;
$$;

revoke all on function public.demo_reset(text) from public, anon;
grant execute on function public.demo_reset(text) to authenticated;

commit;
