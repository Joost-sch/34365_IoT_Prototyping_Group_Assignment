-- state the companion shows now
create or replace function public.current_pet_state()
returns int
language sql
stable
security definer
set search_path = ''
as $$
    select coalesce(
        
        (select pet_state from public.downlink_queue order by id desc limit 1),
        (select pet_state::int from public.character_logs
          where device_id = 'character-device' order by time_received desc limit 1),
        0);
$$;
