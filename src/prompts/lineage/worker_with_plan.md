{{ task }}

## Plan from the planner
{{ plan }}

## How to work
- Follow the plan step by step, in order. If a step turns out to be wrong, fix it in the
  smallest way that still meets the task, and say so in your reasoning.
- Edit only `{{ source_path }}`. Do not create, edit or delete any other file: changes elsewhere
  are discarded.
{% if check_command %}- Run `{{ check_command }}` after your changes and before submitting. Submit only when it succeeds.
{% endif %}
